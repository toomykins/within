#include <execinfo.h>
#include <fcntl.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif
#include <pthread.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "game.h"
#include "core/devenv.h"
#include "memberpages.h"
#include "memcap.h"
#include "net/link.h"
#include "profile.h"
#include "security.h"
#include "tools/options.h"
#include "tools/ss13.h"
#ifdef WITHIN_HAVE_JPEG
#include "jpeg/jpeg.h"
#endif
#ifdef WITHIN_HAVE_NETCLIENT
#include "netclient/netclient.h"
#endif
#ifdef WITHIN_HAVE_SS14
#include "ss14/keeper.h"
#endif
#ifdef WITHIN_HAVE_SQLITE
#include "sqlitedb/sqlitedb.h"
#endif

using namespace within;

namespace {
game::Game* volatile gGame = nullptr;  // null while one world is gone and the next not loaded
std::mutex gGameLife;                  // held to end a world, and by the watchdog while it looks at one
game::Requests gRequests;
#ifdef WITHIN_HAVE_SS14
ss14::Keeper gKeeper;
// Until the server listens. The signal ends it then as if this were not here.
void onEarlyStop(int sig) {
    gKeeper.told();
    std::signal(sig, SIG_DFL);
    raise(sig);
}
#endif
void onSignal(int) {
    gRequests.stop = true;
#ifdef WITHIN_HAVE_SS14
    gKeeper.told();
#endif
}
void onReboot(int) { gRequests.reboot = true; }

// SIGUSR2 prints where the game thread is: native frames, then the DM proc stack of the running task. It is the
// only way to tell a spinning tick from a slow one in a live server, and is read-only, so the world carries on.
void onDump(int) {
    void* frames[40];
    int depth = backtrace(frames, 40);
    static const char head[] = "\nwithin_d: SIGUSR2 stack\n";
    if (write(2, head, sizeof head - 1) < 0) {}
    backtrace_symbols_fd(frames, depth, 2);
}

// The DM stack, from outside the game thread. The game may be changing what is read here, so a copy of the process reads
// it: if that goes wrong, only the copy ends.
void dmStack() {
    game::Game* g = gGame;
    if (!g) return;
    const pid_t copy = fork();
    if (copy == 0) {
        for (int sig : {SIGSEGV, SIGBUS, SIGABRT, SIGFPE, SIGILL}) std::signal(sig, SIG_DFL);
        prctl(PR_SET_DUMPABLE, 0);
        alarm(5);
        auto& in = g->interp();
        if (in.curTask && in.curTask->top) {
            const std::string t = in.traceBlock(in.curTask->top, "stall") + "\n";
            if (write(2, t.data(), t.size()) < 0) {}
        }
        _exit(0);
    }
    if (copy < 0) return;
    int status = 0;
    while (waitpid(copy, &status, 0) < 0 && errno == EINTR) {}
    if (!WIFEXITED(status)) std::fputs("stall: the DM stack could not be read\n", stderr);
}

using Clock = std::chrono::steady_clock;

bool gDates = true;  // in front of the server's own lines

void stamp(FILE* f, const std::string& msg) {
    if (!gDates) {
        std::fprintf(f, "%s\n", msg.c_str());
        std::fflush(f);
        return;
    }
    time_t t = time(nullptr);
    struct tm tmv;
    localtime_r(&t, &tmv);
    char b[32];
    std::strftime(b, sizeof b, "%Y/%m/%d %H:%M:%S", &tmv);
    std::fprintf(f, "%s %s\n", b, msg.c_str());
    std::fflush(f);
}

long statusKb(const char* key) {
    std::ifstream f("/proc/self/status");
    std::string line;
    size_t n = std::strlen(key);
    while (std::getline(f, line))
        if (line.compare(0, n, key) == 0) return std::atol(line.c_str() + n);
    return 0;
}

std::string fmtDur(double us) {
    char b[32];
    if (us >= 1e6)
        std::snprintf(b, sizeof b, "%.2fs", us / 1e6);
    else if (us >= 1e3)
        std::snprintf(b, sizeof b, "%.2fms", us / 1e3);
    else
        std::snprintf(b, sizeof b, "%.0fus", us);
    return b;
}

std::string stats(std::vector<double> v) {
    if (v.empty()) return "n=0";
    std::sort(v.begin(), v.end());
    double sum = 0;
    for (double x : v) sum += x;
    char b[200];
    std::snprintf(b, sizeof b, "p50=%s p95=%s max=%s mean=%s", fmtDur(v[v.size() / 2]).c_str(),
                  fmtDur(v[std::min(v.size() - 1, size_t(double(v.size()) * 0.95))]).c_str(), fmtDur(v.back()).c_str(),
                  fmtDur(sum / double(v.size())).c_str());
    return b;
}

// Digit-folded cluster key: "x=12 y=7" and "x=3 y=9" are one fault site.
std::string fold(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] >= '0' && s[i] <= '9') {
            if (o.empty() || o.back() != '#') o.push_back('#');
        } else {
            o.push_back(s[i]);
        }
    }
    return o;
}

struct RuntimeClusters {
    struct C {
        uint64_t count = 0;
        std::string first;
        int64_t worldTicks = 0;
    };
    std::vector<std::string> order;
    std::map<std::string, C> by;
    uint64_t total = 0, lastTotal = 0;
    std::string header;
    bool pending = false;

    void finish(const std::string& key, int64_t t) {
        auto it = by.find(key);
        if (it == by.end()) {
            order.push_back(key);
            it = by.emplace(key, C{}).first;
            it->second.first = key;
            it->second.worldTicks = t;
        }
        it->second.count++;
        total++;
        pending = false;
    }
    void line(const std::string& l, int64_t t) {
        if (l.rfind("runtime error:", 0) == 0) {
            if (pending) finish(fold(header), t);
            header = l;
            pending = true;
        } else if (pending) {
            if (l.rfind("  source file:", 0) == 0)
                finish(fold(header) + " @" + fold(l.substr(14)), t);
            else
                finish(fold(header), t);
        }
    }
};

constexpr const char* kUsage = "usage: within_d WORLD.dmb [port] [options]; within_d -help lists the options\n";

constexpr const char* kHelp =
    "usage: within_d WORLD.dmb [port] [options]\n"
    "       within_d -dmb WORLD.dmb [options]\n"
    "Runs WORLD.dmb and serves it to BYOND clients. The first form is DreamDaemon's and listens on every address of\n"
    "the machine, at the port or at any free one; the second listens on 127.0.0.1 only. Options may come first or "
    "last.\n"
    "\n"
    "DreamDaemon's options:\n"
    "  -ultrasafe | -safe | -trusted   what the world may touch: no file; files in its folder; everything.\n"
    "                          Default -ultrasafe. With more than one, the strictest counts\n"
    "  -port N, -ip ADDRESS    where to listen\n"
    "  -ports RANGE            ports that may be used, such as 5000-5010,6000; without a port, the first free one\n"
    "  -cd DIR                 the working directory, from the world's folder (default: that folder)\n"
    "  -params DATA            world.params, as in a=1&b=2\n"
    "  -log FILE               everything the server prints goes to this file in the world's folder\n"
    "  -logself                the same, to the world's name with .log\n"
    "  -invisible              world.visibility is 0; -public or -private after it takes it back. No world is\n"
    "                          announced to the BYOND hub, with any of them or without\n"
    "  -once                   end when the last player has left\n"
    "  -quiet                  leave out the lines about a normal start\n"
    "  -nologdates             no date in front of the server's own lines\n"
    "  -verbose                a line for each step of a connection\n"
    "  -core                   allow a core dump\n"
    "  -version                print the version and stop\n"
    "  Taken, with a line that says they do nothing: -close, -map-threads N, -nowebclient, -trace,\n"
    "  -unsafe_diag, -webclient, and -profile without a FILE (see -help dev)\n"
    "  Refused: -cgi, -console, -home, -suid, -suidself\n"
    "\n"
    "Options of within's own:\n"
    "  -listen HOST:PORT       where to listen; [::]:PORT is every address, IPv6 too. -addr HOST gives the host alone\n"
    "  -memlimit L             limit on the memory in use: auto (70% of the machine's, the default), off, NN% or a\n"
    "                          size such as 8GiB\n"
    "  -worldlog off|stderr|stdout|FILE[,...]   where the world's output goes (default stderr)\n"
    "  -worldlog-rate N        at most N lines of it a second (default 500; 0: no limit)\n"
    "  -no-export-net          no world.Export() to other machines\n"
    "  -no-hub-verify          remote players with a BYOND account join as guests. The default, -hub-verify, has\n"
    "                          hub.byond.com certify each of them, as DreamDaemon does, and refuses the others;\n"
    "                          while it cannot be reached, only guests can join. From 127.0.0.1 any name is\n"
    "                          believed in either case\n"
    "  -bridge-secret FILE     believe a bridge that knows the secret in FILE, 32 characters or more, when it says "
    "who\n"
    "                          its players are and where they come from. Only its owner may be able to read FILE.\n"
    "                          The variable WITHIN_BRIDGE_SECRET may hold the secret instead\n"
#ifdef WITHIN_HAVE_SS14
    "  -ss14 [PORT]            let players of the Space Station 14 launcher in too, on PORT (default 1212, UDP and "
    "TCP).\n"
    "                          The next argument is PORT if it is a whole number\n"
    "  -ss14-bridge DIR        the folder of ss14/build.sh (default: ss14 beside this program)\n"
    "  -ss14-data DIR          where the bridge keeps the players' accounts, its settings and its files (default: a\n"
    "                          folder for this world in ~/.local/state/within/ss14)\n"
    "  -ss14-wait DUR          when the server dies or the world ends it, keep these players for DUR, 10m at most,\n"
    "                          for the next server with the same folder. Not after SIGTERM or SIGINT\n"
#endif
    "  -worlddir DIR           the world is the only .dmb in this folder\n"
    "  -dmb FILE, -rsc FILE    the world, and its resources (default: the .rsc beside the .dmb)\n"
    "\n"
    "SIGTERM ends the world and the server, SIGUSR1 reboots the world, SIGUSR2 prints where the server is.\n"
    "-help dev lists the options for measuring and testing.\n";

constexpr const char* kHelpDev =
    "Options for measuring and testing within; DUR is a time such as 30s or 1m30s:\n"
    "  -runtimes DUR           report the runtime errors, counted by kind\n"
    "  -tickmetrics DUR        report the time ticks take\n"
    "  -memlog DUR             report the memory in use\n"
    "  -stall DUR              print the stack of a tick that takes longer\n"
    "  -profile FILE           write a CPU profile by DM proc and instruction, for within/tools/dmprofile.py;\n"
    "                          the word after -profile is always its file, never the world or the port\n"
    "  -textlog                log the text sent to clients\n"
    "  -v                      the same as -verbose\n"
    "  -tickms MS              wall time of a tick (default: the world's own tick_lag)\n"
    "  -guestckey CKEY         one ckey for every guest\n"
    "  -topic-file FILE        deliver each line of FILE as a click of the first player\n";

struct Ignored {
    const char* name;
    bool value;
    const char* why;
};
constexpr Ignored kIgnored[] = {
    {"-close", false, "the server ends with its world in any case"},
    {"-map-threads", true, "the map is sent from one thread"},
    {"-nowebclient", false, "there is no webclient"},
    {"-webclient", false, "there is no webclient"},
    {"-profile", false, "the profiler of within is -profile FILE"},
    {"-trace", false, "there is no trace log"},
    {"-unsafe_diag", false, "SIGUSR2 is never held back"},
};
struct Refused {
    const char* name;
    const char* why;
};
constexpr Refused kRefused[] = {
    {"-cgi", "a world cannot run as a CGI program here"},
    {"-console", "there is no console; SIGTERM ends the server and SIGUSR1 reboots the world"},
    {"-home", "a world has one folder here; -cd DIR names another one"},
    {"-suid", "start the server as the user it is to run as"},
    {"-suidself", "start the server as the user it is to run as"},
};

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    return s;
}

// The ports of "5000-5010,6000", in order; empty when it is not that.
std::vector<uint16_t> parsePorts(const std::string& spec) {
    std::vector<uint16_t> out;
    size_t at = 0;
    auto number = [&]() -> int {
        int v = 0;
        size_t from = at;
        while (at < spec.size() && at < from + 5 && spec[at] >= '0' && spec[at] <= '9') v = v * 10 + (spec[at++] - '0');
        return at == from || v > 65535 ? 0 : v;
    };
    for (;;) {
        int lo = number(), hi = lo;
        if (at < spec.size() && spec[at] == '-') at++, hi = number();
        if (!lo || hi < lo || out.size() > 65535) return {};
        for (int p = lo; p <= hi; p++) out.push_back(uint16_t(p));
        if (at == spec.size()) return out;
        if (spec[at++] != ',') return {};
    }
}

// Sets the listening host, or says why it cannot. An IPv6 address may be in brackets.
std::string setHost(game::Config& cfg, std::string host) {
    if (host.size() > 1 && host.front() == '[' && host.back() == ']') host = host.substr(1, host.size() - 2);
    if (host.empty())
        return "no address. Say 127.0.0.1 for this machine only, 0.0.0.0 or [::] for every address of the machine";
    cfg.bindAddr = host;
    return {};
}

// Sets host and port from HOST:PORT, or says why it cannot.
std::string setListen(game::Config& cfg, const std::string& at) {
    size_t c = at.rfind(':');
    std::string port = c == std::string::npos ? "" : at.substr(c + 1);
    bool digits = !port.empty() && port.size() <= 5 && port.find_first_not_of("0123456789") == std::string::npos;
    if (!digits || std::stoi(port) > 65535) return "expected HOST:PORT";
    std::string host = at.substr(0, c);
    if (host.find(':') != std::string::npos && host.front() != '[')
        return "put an IPv6 address in brackets, [::1]:PORT";
    cfg.port = uint16_t(std::stoi(port));
    return setHost(cfg, host);
}

std::string printHost(const std::string& host) { return host.find(':') == std::string::npos ? host : "[" + host + "]"; }

// Reads the secret of the trusted link, or says why it cannot.
std::string readSecret(const std::string& file, std::string& secret) {
    const int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return std::strerror(errno);
    struct stat st{};
    char buf[1025];
    std::string why;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode))
        why = "not a file";
    else if (st.st_uid != geteuid() && st.st_uid != 0)
        why = "it belongs to another user";
    else if (st.st_mode & 077)
        why = "others can read it; run chmod 600 on it";
    const ssize_t n = why.empty() ? read(fd, buf, sizeof buf) : 0;
    close(fd);
    if (!why.empty()) return why;
    if (n < 0 || size_t(n) == sizeof buf) return "it cannot be read, or is too long";
    secret.assign(buf, size_t(n));
    explicit_bzero(buf, sizeof buf);
    return {};
}

// Whether `file` is in the folder of the world or in `work`, where a world that runs -safe reads files too.
bool worldCanRead(const std::string& file, const std::string& dmb, const std::string& work) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path at = fs::canonical(file, ec), home = fs::canonical(dmb, ec).parent_path();
    for (const fs::path& root : {home, fs::weakly_canonical(home / work, ec)}) {
        const fs::path in = at.lexically_relative(root);
        if (!in.empty() && *in.begin() != "..") return true;
    }
    return false;
}

// The one .dmb in `dir`; empty, with the reason, when there is none or a choice.
std::string onlyWorldIn(const std::string& dir, std::string& why) {
    std::error_code ec;
    std::string found;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (e.path().extension() != ".dmb") continue;
        if (!found.empty()) {
            why = "it holds more than one .dmb; name the one";
            return {};
        }
        found = e.path().string();
    }
    if (found.empty()) why = ec ? ec.message() : "it holds no .dmb";
    return found;
}

// Sends all that is printed as errors to `name` in the world's folder, or says why it cannot.
std::string logTo(const std::string& name, const std::string& dmb, const std::string& rsc) {
    if (name.empty() || name.front() == '/' || name.find("..") != std::string::npos)
        return "only a file in the world's folder may be named; -worldlog FILE takes any path";
    std::error_code ec;
    const std::filesystem::path at = std::filesystem::canonical(dmb, ec).parent_path() / name;
    for (const std::string& taken : {dmb, rsc})
        if (std::filesystem::equivalent(at, taken, ec)) return "that is a file of the world";
    int fd = open(at.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
    if (fd < 0 || dup2(fd, 2) < 0) return std::strerror(errno);
    close(fd);
    return {};
}

}  // namespace

int main(int argc, char** argv) {
#ifdef WITHIN_HAVE_JPEG
    jpeg::install();
#endif
    Options opt("within_d", kUsage, argc, argv);
    game::Config cfg;
    bool hubVerify = true;
    cfg.linkSecret = vm::takeSecretEnv("WITHIN_BRIDGE_SECRET");
    bool linked = !cfg.linkSecret.empty();
    cfg.logText = false;
    std::string world, dir, worldLog = "stderr", topicFile, logFile, secretFile, profilePath;
    std::vector<std::string> notes;
    std::vector<uint16_t> ports;
    double stallAfter = 0;
    bool textLog = false;
    bool verbose = false;
    bool exportNet = true;
    bool portGiven = false, levelGiven = false, logSelf = false, once = false, quiet = false;
    double runtimesEvery = 0, tickEvery = 0, memEvery = 0;
    std::string memLimitSpec = "auto";
#ifdef WITHIN_HAVE_SS14
    ss14::Settings ss14Set;
    bool ss14On = false, coreDumps = false;
#endif
    int logRate = 500;
    auto setPort = [&](long long p) {
        cfg.port = uint16_t(p);
        portGiven = true;
    };
    while (opt.next()) {
        vm::SecurityLevel level;
        if (!opt.isOption()) {
            const std::string text = opt.arg();
            if (world.empty() && cfg.dmbPath.empty() && !text.empty()) {
                world = text;
            } else if (!world.empty() && !portGiven) {
                opt.positional("port");
                setPort(opt.whole(0, 65535));
            } else {
                opt.unknown();
            }
        } else if (opt.flag("-h") || opt.flag("-help") || opt.flag("--help")) {
            std::fputs(opt.next() && opt.flag("dev") ? kHelpDev : kHelp, stdout);
            return 0;
        } else if (opt.flag("-version")) {
            std::puts("within, for worlds and clients of BYOND 516 (516.1684)");
            return 0;
        } else if (vm::parseSecurityFlag(lower(opt.arg()), level)) {
            cfg.security = levelGiven ? std::min(cfg.security, level) : level;
            levelGiven = true;
        } else if (opt.value("-port")) {
            setPort(opt.whole(0, 65535));
        } else if (opt.value("-ports")) {
            ports = parsePorts(opt.text());
            if (ports.empty()) opt.fail(std::string("-ports ") + opt.text() + ": expected a range such as 5000-5010");
        } else if (opt.value("-ip") || opt.value("-addr")) {
            std::string why = setHost(cfg, opt.text());
            if (!why.empty()) opt.fail(std::string(opt.name()) + " " + opt.text() + ": " + why);
        } else if (opt.value("-listen")) {
            std::string why = setListen(cfg, opt.text());
            if (!why.empty()) opt.fail(std::string("-listen ") + opt.text() + ": " + why);
            portGiven = true;
        } else if (opt.value("-cd"))
            cfg.workDir = opt.text();
        else if (opt.value("-params"))
            cfg.params += (cfg.params.empty() ? "" : "&") + std::string(opt.text());
        else if (opt.value("-log"))
            logFile = opt.text();
        else if (opt.flag("-logself"))
            logSelf = true;
        else if (opt.flag("-invisible"))
            cfg.invisible = true;
        else if (opt.flag("-public") || opt.flag("-private")) {
            cfg.invisible = false;
            notes.push_back(std::string(opt.arg()) + " announces nothing: within has no part in the BYOND hub");
        } else if (opt.flag("-once"))
            once = true;
        else if (opt.flag("-quiet"))
            quiet = true;
        else if (opt.flag("-nologdates"))
            gDates = false;
        else if (opt.flag("-verbose") || opt.flag("-v"))
            verbose = true;
        else if (opt.flag("-core")) {
            rlimit lim{};
            getrlimit(RLIMIT_CORE, &lim);
            lim.rlim_cur = lim.rlim_max;
            setrlimit(RLIMIT_CORE, &lim);
#ifdef WITHIN_HAVE_SS14
            coreDumps = true;
#endif
        } else if (opt.value("-worlddir"))
            dir = opt.text();
        else if (opt.value("-dmb"))
            cfg.dmbPath = opt.text();
        else if (opt.value("-rsc"))
            cfg.rscPath = opt.text();
        else if (opt.value("-guestckey"))
            cfg.guestCkey = opt.text();
        else if (opt.flag("-hub-verify"))
            hubVerify = true;
        else if (opt.flag("-no-hub-verify"))
            hubVerify = false;
        else if (opt.value("-tickms"))
            cfg.tickMs = int(opt.whole(0, 60000));
        else if (opt.value("-runtimes"))
            runtimesEvery = opt.duration();
        else if (opt.value("-tickmetrics"))
            tickEvery = opt.duration();
        else if (opt.value("-memlog"))
            memEvery = opt.duration();
        else if (opt.value("-memlimit"))
            memLimitSpec = opt.text();
        else if (opt.value("-worldlog"))
            worldLog = opt.text();
        else if (opt.value("-worldlog-rate"))
            logRate = int(opt.whole(0, INT32_MAX));
        else if (opt.value("-topic-file"))
            topicFile = opt.text();
        else if (opt.flag("-profile") && opt.hasValue() && opt.value("-profile"))
            profilePath = opt.profileFile();
        else if (opt.value("-stall"))
            stallAfter = opt.duration();
        else if (opt.flag("-textlog"))
            textLog = true;
        else if (opt.flag("-no-export-net"))
            exportNet = false;
#ifdef WITHIN_HAVE_SS14
        else if (opt.numberOrNone("-ss14")) {
            ss14On = true;
            if (*opt.text()) ss14Set.port = uint16_t(opt.whole(1, 65535));
        } else if (opt.value("-ss14-bridge"))
            ss14Set.bridge = opt.text();
        else if (opt.value("-ss14-data"))
            ss14Set.data = opt.text();
        else if (opt.value("-ss14-wait")) {
            if (opt.duration() > 600)
                opt.fail(std::string("-ss14-wait ") + opt.text() + ": 10m at most, as no player waits longer");
            ss14Set.wait = int(opt.duration() + 0.999);
        }
#endif
        else if (opt.value("-bridge-secret")) {
            std::string why = readSecret(opt.text(), cfg.linkSecret);
            if (!why.empty()) opt.fail(std::string("-bridge-secret ") + opt.text() + ": " + why);
            secretFile = opt.text();
            linked = true;
        } else {
            for (const Refused& x : kRefused)
                if (opt.flag(x.name)) opt.fail(std::string(x.name) + " is not supported: " + x.why);
            bool known = false;
            for (const Ignored& x : kIgnored)
                if (x.value ? opt.value(x.name) : opt.flag(x.name)) {
                    notes.push_back(std::string(x.name) + " does nothing here: " + x.why);
                    known = true;
                    break;
                }
            if (!known) opt.unknown();
        }
    }
    if (int(!world.empty()) + int(!cfg.dmbPath.empty()) + int(!dir.empty()) > 1)
        opt.fail("more than one world given; name it once, alone or with -dmb or -worlddir");
    if (!dir.empty()) {
        std::string why;
        cfg.dmbPath = onlyWorldIn(dir, why);
        if (cfg.dmbPath.empty()) opt.fail("-worlddir " + dir + ": " + why);
    }
    if (!world.empty()) {
        if (std::filesystem::path(world).extension() != ".dmb") world += ".dmb";
        cfg.dmbPath = world;
        if (cfg.bindAddr.empty()) cfg.bindAddr = "0.0.0.0";
    }
    if (cfg.bindAddr.empty()) cfg.bindAddr = "127.0.0.1";
    if (cfg.dmbPath.empty()) opt.fail("no world given");
#ifdef WITHIN_HAVE_SS14
    if (!ss14On && (!ss14Set.bridge.empty() || !ss14Set.data.empty() || ss14Set.wait))
        opt.fail("-ss14-bridge, -ss14-data and -ss14-wait do nothing without -ss14");
    if (ss14On && linked)
        opt.fail("-ss14 makes a secret of its own for its bridge; leave out -bridge-secret and WITHIN_BRIDGE_SECRET");
    if (ss14On && cfg.port == ss14Set.port)
        opt.fail("-ss14 " + std::to_string(cfg.port) +
                 ": that is the port of the game; the bridge needs one of its own");
#endif
    while (!cfg.linkSecret.empty() && std::isspace(static_cast<unsigned char>(cfg.linkSecret.back())))
        cfg.linkSecret.pop_back();
    if (linked && cfg.linkSecret.size() < net::kLinkSecretMin)
        opt.fail("the secret of the bridge is shorter than " + std::to_string(net::kLinkSecretMin) + " characters");
    if (cfg.port && !ports.empty() && std::find(ports.begin(), ports.end(), cfg.port) == ports.end())
        opt.fail("port " + std::to_string(cfg.port) + " is not one of -ports");
    cfg.ports = ports;
    if (access(cfg.dmbPath.c_str(), R_OK) != 0) {
        std::fprintf(stderr, "within_d: cannot open file %s: %s\n", cfg.dmbPath.c_str(), std::strerror(errno));
        return 1;
    }
    if (!secretFile.empty() && worldCanRead(secretFile, cfg.dmbPath, cfg.workDir))
        opt.fail("-bridge-secret " + secretFile + ": the world can read it; keep it outside the world's folder");
#ifdef WITHIN_HAVE_SS14
    if (ss14On) {
        if (std::string why = ss14::prepare(ss14Set, cfg.dmbPath); !why.empty()) {
            std::fprintf(stderr, "within_d: -ss14: %s\n", why.c_str());
            return 1;
        }
        if (worldCanRead(ss14Set.data, cfg.dmbPath, cfg.workDir))
            opt.fail("-ss14: the world can read " + ss14Set.data +
                     ", where the bridge keeps its files; -ss14-data DIR names a folder outside the world's");
        ss14Set.dates = gDates;
        ss14Set.quiet = quiet;
        cfg.linkSecret = ss14Set.secret;
    }
#endif
    if (logSelf) logFile = std::filesystem::path(cfg.dmbPath).stem().string() + ".log";
    if (!logFile.empty()) {
        const std::string rsc =
            cfg.rscPath.empty() ? std::filesystem::path(cfg.dmbPath).replace_extension(".rsc").string() : cfg.rscPath;
        if (std::string why = logTo(logFile, cfg.dmbPath, rsc); !why.empty()) {
            std::fprintf(stderr, "within_d: -log %s: %s\n", logFile.c_str(), why.c_str());
            return 1;
        }
    }

    for (const std::string& n : notes) std::fprintf(stderr, "within_d: %s\n", n.c_str());
    if (!cfg.invisible && !quiet)
        std::fprintf(stderr, "within_d: this world is not announced to the BYOND hub; players need its address\n");
    if (linked && !quiet) std::fprintf(stderr, "within_d: a bridge that knows the secret may name its players\n");
    if (!quiet) std::fprintf(stderr, "within_d: security level -%s\n", vm::securityName(cfg.security));

#ifdef WITHIN_HAVE_SS14
    if (ss14On) {
        // No other program of this user, such as one the world starts, may read the secret from this one's memory
        if (!coreDumps) prctl(PR_SET_DUMPABLE, 0);
        if (std::string why = gKeeper.start(ss14Set); !why.empty()) {
            std::fprintf(stderr, "within_d: -ss14: %s\n", why.c_str());
            return 1;
        }
        vm::wipe(ss14Set.secret);
        std::signal(SIGINT, onEarlyStop);
        std::signal(SIGTERM, onEarlyStop);
        if (!quiet)
            std::fprintf(stderr,
                         "within_d: players of the SS14 launcher may join on port %d; their accounts are in %s\n",
                         ss14Set.port, ss14Set.data.c_str());
    }
#endif

    // Where the world's own output goes: any mix of off, stderr, stdout and file paths.
    std::vector<FILE*> sinks;
    {
        std::string rest = worldLog;
        while (!rest.empty()) {
            size_t c = rest.find(',');
            std::string one = rest.substr(0, c);
            rest = c == std::string::npos ? "" : rest.substr(c + 1);
            if (one == "off" || one.empty()) continue;
            if (one == "stderr")
                sinks.push_back(stderr);
            else if (one == "stdout")
                sinks.push_back(stdout);
            else if (FILE* f = std::fopen(one.c_str(), "a"))
                sinks.push_back(f);
            else {
                std::fprintf(stderr, "within_d: -worldlog %s: %s\n", one.c_str(), std::strerror(errno));
                return 1;
            }
        }
    }

    if (hubVerify)
        cfg.hubHost = "hub.byond.com";
    else
        stamp(stderr, "-no-hub-verify: remote players with a BYOND account are guests here");

    uint64_t memLimit = 0;
    {
        std::string merr;
        if (!vm::parseMemLimit(memLimitSpec, memLimit, merr)) {
            std::fprintf(stderr, "within_d: %s\n", merr.c_str());
            return 2;
        }
    }
    cfg.logText = textLog;
    RuntimeClusters rt;
#ifdef WITHIN_HAVE_NETCLIENT
    auto netEngine = exportNet ? netclient::makeEngine() : nullptr;
    vm::NetEngine* net = netEngine.get();
#else
    vm::NetEngine* net = nullptr;
#endif
    std::unique_ptr<game::MemberPages> memberPages;
    if (!cfg.linkSecret.empty()) {
        memberPages = std::make_unique<game::MemberPages>(net);
        net = memberPages.get();
        cfg.onLinked = [&](const std::string& key, uint32_t createdDay) { memberPages->add(key, createdDay); };
    }
    auto g = std::make_unique<game::Game>();
    // world.log arrives line by line on the game thread; the net: lines come from the IO thread.
    uint64_t lineSecond = 0, linesThisSecond = 0, suppressed = 0;
    Clock::time_point nextRefusal{};  // the IO thread's
    cfg.log = [&](const std::string& s) {
        if (s.rfind("net:", 0) == 0) {
            bool show = verbose || s.find("dropping") != std::string::npos;
            // Anybody can cause these
            if (const auto now = Clock::now(); s.find("refusing") != std::string::npos && now >= nextRefusal) {
                show = true;
                nextRefusal = now + std::chrono::seconds(1);
            }
            if (show) stamp(stderr, s);
            return;
        }
        if (runtimesEvery > 0) {
            size_t p = 0;
            int64_t t = gGame ? gGame->interp().now() : 0;
            while (p <= s.size()) {
                size_t e = s.find('\n', p);
                if (e == std::string::npos) e = s.size();
                rt.line(s.substr(p, e - p), t);
                p = e + 1;
            }
        }
        if (logRate > 0) {
            uint64_t sec =
                uint64_t(std::chrono::duration_cast<std::chrono::seconds>(Clock::now().time_since_epoch()).count());
            if (sec != lineSecond) {
                if (suppressed) {
                    for (FILE* f : sinks)
                        stamp(f, "world.log: " + std::to_string(suppressed) + " lines suppressed by -worldlog-rate");
                    suppressed = 0;
                }
                lineSecond = sec;
                linesThisSecond = 0;
            }
            if (++linesThisSecond > uint64_t(logRate)) {
                suppressed++;
                return;
            }
        }
        for (FILE* f : sinks) std::fprintf(f, "%s\n", s.c_str());
    };

    // Periodic reports run on the game thread, after a tick, so they read interpreter state without a lock.
    auto t0 = Clock::now();
    auto nextRt = t0 + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(runtimesEvery));
    auto nextTick = t0 + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(tickEvery));
    auto nextMem = t0 + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(memEvery));
    const bool faultHistReport = devEnv("WITHIN_FAULT_HIST") != nullptr;
    auto nextFaultHist = t0;
    uint64_t lastFaultCount = 0;
    long peakKb = 0;
    bool memStarted = false;
    unsigned memLines = 0;
    auto memLine = [&](const char* tag) {
        long rss = statusKb("VmRSS:");
        peakKb = std::max(peakKb, statusKb("VmHWM:"));
        auto& in = gGame->interp();
        char b[700];
        double el = std::chrono::duration<double>(Clock::now() - t0).count();
        std::snprintf(
            b, sizeof b,
            "memlog %s t+%.0fs rss=%ldMiB peak=%ldMiB world.time=%.1f instrs=%llu calls=%llu faults=%llu defects=%llu "
            "tasks=%zu sessions=%zu",
            tag, el, rss / 1024, peakKb / 1024, in.worldTime(), (unsigned long long)in.stats.instrs,
            (unsigned long long)in.stats.calls, (unsigned long long)in.stats.faults,
            (unsigned long long)in.stats.defects, in.pending(), gGame->sessionCount());
        stamp(stderr, b + ss13::probeTicker(in) + gGame->describeSessions());
        // Counters on every line; the O(world) owner walk (as in the -memlimit stop) on every 10th and the first.
        bool full = memLines++ % 10 == 0;
        stamp(stderr, std::string("memlog ") + tag + " " + vm::memoryOwnerLine(in, full));
    };
    std::vector<double> allTotal;
    cfg.requests = &gRequests;
    bool visited = false;  // someone has played this world
#ifdef WITHIN_HAVE_SS14
    auto ss14Next = t0;
    auto ss14Name = [&] {  // world.name as it is now
        vm::Interp& in = gGame->interp();
        const DmString* name = in.heap.strings().find("name");
        const Value v = name ? in.worldVar(name) : Value();
        gKeeper.worldName(v.isString() ? std::string(v.str()->view())
                                       : std::filesystem::path(cfg.dmbPath).stem().string());
    };
#endif
    cfg.onTick = [&]() {
        vm::memCapCheck(gGame->interp());
        if (once) {
            if (gGame->sessionCount())
                visited = true;
            else if (visited)
                gRequests.stop = true;
        }
        auto now = Clock::now();
#ifdef WITHIN_HAVE_SS14
        if (ss14On && now >= ss14Next) {
            ss14Next = now + std::chrono::seconds(1);
            ss14Name();
            if (gKeeper.lost()) {
                ss14On = false;
                stamp(stderr,
                      "ss14: the keeper of the bridge has ended, and the bridge with it. The game goes on; "
                      "players of the SS14 launcher can join again when the server is started anew");
            }
        }
#endif
        // -topic-file: each line is delivered as a Topic to the first live session, then the file is removed.
        // It stands in for a browse() window's links while the client has none.
        if (!topicFile.empty()) {
            if (FILE* tf = std::fopen(topicFile.c_str(), "r")) {
                char line[1024];
                std::vector<std::string> hrefs;
                while (std::fgets(line, sizeof line, tf)) {
                    std::string l = line;
                    while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
                    if (!l.empty()) hrefs.push_back(l);
                }
                std::fclose(tf);
                std::remove(topicFile.c_str());
                for (const auto& h : hrefs) {
                    if (h.rfind("set ", 0) == 0) {
                        stamp(stderr, "topic-file: " + h + (gGame->injectSet(h.substr(4)) ? "" : " (failed)"));
                        continue;
                    }
                    stamp(stderr,
                          std::string("topic-file: ") + h + (gGame->injectTopic(h) ? "" : " (no live session)"));
                }
            }
        }
        if (memEvery > 0) {
            if (!memStarted) {
                memStarted = true;
                memLine("start");
            }
            if (now >= nextMem) {
                nextMem += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(memEvery));
                memLine("tick");
            }
        }
        if (runtimesEvery > 0 && now >= nextRt) {
            nextRt += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(runtimesEvery));
            if (rt.total != rt.lastTotal) {
                rt.lastTotal = rt.total;
                stamp(stderr, "runtimes: " + std::to_string(rt.total) + " total, " + std::to_string(rt.by.size()) +
                                  " clusters, " + std::to_string(gGame->interp().stats.defects) +
                                  " vm defects, 0 dropped");
                for (const auto& k : rt.order) {
                    const auto& c = rt.by[k];
                    char b[64];
                    std::snprintf(b, sizeof b, "  x%-6llu @t=%-8lld ", (unsigned long long)c.count,
                                  (long long)c.worldTicks);
                    stamp(stderr, std::string(b) + c.first);
                }
            }
        }
        // WITHIN_FAULT_HIST=1: the VM's per-source-line fault histogram (a world with its own /world/Error
        // can keep faults out of world.log, and so out of the clusters above), printed with each -runtimes report.
        if (runtimesEvery > 0 && faultHistReport && now >= nextFaultHist) {
            nextFaultHist += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(runtimesEvery));
            if (gGame->interp().stats.faults != lastFaultCount) {
                lastFaultCount = gGame->interp().stats.faults;
                stamp(stderr, "fault histogram (" + std::to_string(lastFaultCount) +
                                  " faults; count, line, proc, kind, message, via)");
                std::fprintf(stderr, "%s", gGame->interp().faultHistText().c_str());
            }
        }
        if (tickEvery > 0 && now >= nextTick) {
            nextTick += std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(tickEvery));
            game::TickMetrics m = gGame->drainMetrics();
            std::string s = "server tick timing (n=" + std::to_string(m.ticks) +
                            " ticks, tick_lag=" + std::to_string(gGame->tickLagMs()) + "ms budget):\n";
            s += "  vm exec        " + stats(m.vm) + "\n";
            s += "  broadcast      " + stats(m.broadcast) + "\n";
            s += "  net pump       " + stats(m.pump) + "\n";
            s += "  whole tick     " + stats(m.total) + "\n";
            s += "  ticks over budget: " + std::to_string(m.overBudget) + "\n";
            if (!m.wire.empty()) {
                std::vector<uint64_t> w = m.wire;
                std::sort(w.begin(), w.end());
                uint64_t sum = 0, zero = 0;
                for (uint64_t x : w) {
                    sum += x;
                    if (!x) zero++;
                }
                s += "  per-tick wire volume (bytes, all sessions) mean=" + std::to_string(sum / w.size()) +
                     " p50=" + std::to_string(w[w.size() / 2]) +
                     " p95=" + std::to_string(w[std::min(w.size() - 1, size_t(double(w.size()) * 0.95))]) +
                     " max=" + std::to_string(w.back()) + " zero-ticks=" + std::to_string(zero) + "\n";
            }
            stamp(stderr, s);
        }
    };

    // The world's directory becomes the working directory, and each reboot loads the files anew: a relative path would
    // lead elsewhere by then, and one resolved to the end would miss a new version put behind a link.
    cfg.dmbPath = std::filesystem::absolute(cfg.dmbPath).string();
    if (!cfg.rscPath.empty()) cfg.rscPath = std::filesystem::absolute(cfg.rscPath).string();
#ifdef WITHIN_HAVE_SQLITE
    auto sqlEngine = sqlitedb::makeEngine();
#endif
    std::string err;
    auto load = [&] {
        if (!g->load(cfg, err)) {
            std::fprintf(stderr, "within_d: load %s: %s\n", cfg.dmbPath.c_str(), err.c_str());
            return false;
        }
#ifdef WITHIN_HAVE_SQLITE
        g->interp().sql = sqlEngine.get();
#endif
        g->interp().net = net;
        const char* seed = devEnv("WITHIN_SEED");
        g->interp().seedRandom(seed && *seed ? uint32_t(std::strtoul(seed, nullptr, 10))
                                             : uint32_t(std::time(nullptr)));
        gGame = g.get();
        return true;
    };
    if (!load()) return 1;
    if (std::string why; !profilePath.empty() && !vm::profile::start(profilePath, why)) {
        std::fprintf(stderr, "within_d: -profile %s\n", why.c_str());
        return 1;
    }
    vm::memCapStart(memLimit, []() -> vm::Interp* {
        game::Game* cur = gGame;
        return cur ? &cur->interp() : nullptr;
    });
    if (!quiet)
        stamp(stderr, memLimit ? "memlimit: " + std::to_string(memLimit >> 20) + " MiB resident (" + memLimitSpec + ")"
                               : std::string("memlimit: off"));
    if (!g->listen(err)) {
        std::fprintf(stderr, "within_d: %s\n", err.c_str());
        return 1;
    }
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    std::signal(SIGUSR1, onReboot);
    {
        void* warm[2];
        backtrace(warm, 2);  // loads the unwinder now, so the handler never has to allocate
    }
    std::signal(SIGUSR2, onDump);
    const std::string at = printHost(cfg.bindAddr) + ":" + std::to_string(g->port());
    std::printf("listening on %s\n", at.c_str());
    std::fflush(stdout);
    if (!quiet)
        stamp(stderr, "within_d listening on " + at +
                          (cfg.bindAddr == "0.0.0.0" || cfg.bindAddr == "::" ? ", every address of this machine" : ""));
#ifdef WITHIN_HAVE_SS14
    if (ss14On) {
        ss14Name();
        gKeeper.serve(cfg.bindAddr, g->port());
    }
#endif
    // -stall: once the loop is running, a game thread that makes no progress for DUR gets a stack dump every
    // 250 ms until it moves again, which separates one slow call from a spin.
    std::atomic<bool> done{false};
    std::thread dog;
    if (stallAfter > 0) {
        pthread_t gameThread = pthread_self();
        dog = std::thread([&, gameThread] {
            uint64_t last = 0;
            auto since = Clock::now();
            bool dumped = false;
            while (!done.load()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
                std::lock_guard<std::mutex> alive(gGameLife);
                game::Game* cur = gGame;
                uint64_t hb = cur ? cur->heartbeat.load(std::memory_order_relaxed) : 0;
                if (hb != last || hb == 0) {
                    if (dumped)
                        stamp(stderr,
                              "stall: ended after " +
                                  fmtDur(std::chrono::duration<double, std::micro>(Clock::now() - since).count()));
                    last = hb;
                    since = Clock::now();
                    dumped = false;
                } else if (std::chrono::duration<double>(Clock::now() - since).count() >= stallAfter) {
                    if (!dumped) {
                        stamp(stderr, "stall: game thread stuck, sampling");
                        dmStack();
                    }
                    dumped = true;
                    pthread_kill(gameThread, SIGUSR2);
                }
            }
        });
    }
    int code = 0;
    while (g->run() == vm::Ending::Reboot && !gRequests.stop) {
        auto began = Clock::now();
        game::Game::Carried carried = g->handOver();
        {
            std::lock_guard<std::mutex> alive(gGameLife);
            gGame = nullptr;
            g.reset();
        }
#ifdef __GLIBC__
        malloc_trim(0);  // the next world is not built on top of what the last one left in the allocator
        if (memEvery > 0)
            stamp(stderr, "memlog between worlds: rss=" + std::to_string(statusKb("VmRSS:") >> 10) +
                              " MiB malloc=" + std::to_string(mallinfo2().uordblks >> 20) + " MiB");
#endif
        gRequests.reboot = false;  // asked of the world that is gone
        visited = false;           // for -once, the players of the old world have yet to come back
        g = std::make_unique<game::Game>();
        g->takeOver(std::move(carried));
        if (!load()) {
            code = 1;
            break;
        }
        stamp(stderr, "world rebooted, loaded in " +
                          fmtDur(std::chrono::duration<double, std::micro>(Clock::now() - began).count()));
    }
    vm::profile::stop();
#ifdef WITHIN_HAVE_SS14
    if (gRequests.stop) gKeeper.told();
    gKeeper.stop();
#endif
    done = true;
    if (dog.joinable()) dog.join();
    if (memEvery > 0 && gGame) memLine("end");
    gGame = nullptr;
    g.reset();
    return code;
}
