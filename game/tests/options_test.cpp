// The command lines the programs take and refuse.
//   options_test WITHIN_D WITHIN_VMRUN DATA_DIR
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "daemon.h"
#include "net/tests/testutil.h"

namespace fs = std::filesystem;

namespace {

using Args = std::vector<std::string>;

Args with(Args a, const Args& more) {
    a.insert(a.end(), more.begin(), more.end());
    return a;
}

std::string shown(const Args& a) {
    std::string s;
    for (const std::string& x : a) s += x + " ";
    return s;
}

// The program ends by itself with that status and prints `says`.
std::string ends(const Args& args, int status, const std::string& says,
                 const std::vector<std::pair<std::string, std::string>>& env = {}) {
    Daemon d;
    CHECK(d.start(args, env));
    bool ended = d.waitLog("");
    int st = ended ? d.wait() : -1;
    CHECK_MSG(ended && WIFEXITED(st) && WEXITSTATUS(st) == status, shown(args) + "\n" + d.log);
    CHECK_MSG(d.log.find(says) != std::string::npos, shown(args) + "\n" + d.log);
    return d.log;
}

// The program ends with status 2 and prints `why` and the usage text.
void refuses(const Args& args, const std::string& why,
             const std::vector<std::pair<std::string, std::string>>& env = {}) {
    Daemon d;
    d.log = ends(args, 2, why, env);
    CHECK_MSG(d.log.find("usage: ") != std::string::npos, shown(args) + "\n" + d.log);
}

std::string slurp(const fs::path& p) {
    std::ifstream f(p);
    return {std::istreambuf_iterator<char>(f), {}};
}

// The server comes up and prints `says`, into the file `log` when one is given; SIGTERM ends it in order.
void starts(const Args& args, const std::string& says, const fs::path& log = {}) {
    Daemon d;
    CHECK(d.start(args));
    bool up = d.waitLog("listening on ");
    for (int i = 0; up && !log.empty() && i < 500 && slurp(log).find(says) == std::string::npos; i++) ::usleep(10000);
    CHECK_MSG(up && (log.empty() ? d.waitLog(says) : slurp(log).find(says) != std::string::npos),
              shown(args) + "\n" + d.log);
    if (!up) return;
    int st = d.stop();
    CHECK_MSG(WIFEXITED(st) && WEXITSTATUS(st) == 0, shown(args) + "\n" + d.log);
}

// A TCP port of 127.0.0.1 that nothing else takes while this lives.
struct Held {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    int port = 0;
    Held() {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof a;
        if (::bind(fd, reinterpret_cast<sockaddr*>(&a), n) == 0 && ::listen(fd, 1) == 0 &&
            ::getsockname(fd, reinterpret_cast<sockaddr*>(&a), &n) == 0)
            port = ntohs(a.sin_port);
    }
    ~Held() { ::close(fd); }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::fprintf(stderr, "usage: options_test WITHIN_D WITHIN_VMRUN DATA_DIR\n");
        return 2;
    }
    const std::string server = argv[1], vmrun = argv[2], data = argv[3], world = data + "/hello.dmb";
    const Args serve = {server, "-dmb", world, "-no-export-net"};

    refuses({server}, "no world given");
    refuses(with(serve, {"-lisen", "127.0.0.1:0"}), "unknown option -lisen");
    refuses(with(serve, {"--trusted"}), "unknown option --trusted");
    refuses(with(serve, {world}), "unexpected argument");
    refuses(with(serve, {"-listen"}), "-listen needs a value");
    refuses({server, "-dmb", "-trusted"}, "-dmb needs a value");
    refuses(with(serve, {"-port", "65536"}), "-port 65536");
    refuses(with(serve, {"-port", "51OO"}), "-port 51OO");
    refuses(with(serve, {"-memlog", "30"}), "-memlog 30");
    refuses(with(serve, {"-listen", "5100"}), "expected HOST:PORT");
    refuses(with(serve, {"-listen", "127.0.0.1:"}), "expected HOST:PORT");
    refuses(with(serve, {"-listen", ":0"}), "no address");
    refuses(with(serve, {"-addr", ""}), "no address");
    refuses(with(serve, {"-listen", "::1:0"}), "in brackets");
    refuses({vmrun, "-tiks", "5", world}, "unknown option -tiks");
    refuses({vmrun, world, "-ticks"}, "-ticks needs a value");
    refuses({vmrun, "-ticks", "x", world}, "-ticks x");
    refuses({vmrun, "-stats"}, "no world given");

    const fs::path tmp = fs::temp_directory_path() / ("within_options_test_" + std::to_string(::getpid()));
    fs::create_directories(tmp / "one");
    fs::create_directories(tmp / "none");
    fs::create_directories(tmp / "bin");
    fs::copy_file(world, tmp / "one" / "some name.dmb");

    refuses({server, "-worlddir", (tmp / "none").string()}, "it holds no .dmb");
    refuses({server, "-worlddir", data}, "more than one .dmb");
    starts({server, "-worlddir", (tmp / "one").string(), "-listen", "127.0.0.1:0"}, "listening on 127.0.0.1:");
    if (fs::exists("/proc/net/if_inet6")) starts(with(serve, {"-listen", "[::1]:0"}), "listening on [::1]:");

    const std::string lines = (tmp / "one" / "lines.dmb").string(), bare = lines.substr(0, lines.size() - 4);
    fs::copy_file(data + "/cmdline.dmb", lines);
    fs::create_directories(tmp / "one" / "elsewhere");
    std::ofstream(tmp / "one" / "elsewhere" / "marker.txt") << "x";
    const Args here = {"-ip", "127.0.0.1", "-no-export-net"};
    auto stock = [&](const Args& a) { return with(with({server}, a), here); };
    starts(stock({lines, "0", "-trusted"}), "listening on 127.0.0.1:");
    starts(stock({"-Trusted", "-invisible", bare, "0"}), "security level -trusted");
    starts(stock({lines}), "security level -ultrasafe");
    starts(stock({lines, "-safe", "-trusted"}), "security level -safe");
    starts(stock({lines, "-trusted", "-ultrasafe", "-safe"}), "security level -ultrasafe");
    starts(stock({lines, "-nowebclient"}), "-nowebclient does nothing here");
    starts(stock({lines, "-map-threads", "4"}), "-map-threads does nothing here");
    starts(stock({lines}), "not announced to the BYOND hub");
    starts(stock({lines}), "params []\nvisibility 1\n");
    starts(stock({lines, "-invisible", "-public"}), "visibility 1\n");
    starts(stock({lines, "-trusted", "-invisible", "-cd", "elsewhere", "-params", "a=1&b=2", "-params", "b=3"}),
           "params {\"a\":\"1\",\"b\":[\"2\",\"3\"]}\nvisibility 0\nmarker 1");
    refuses(stock({lines, "0", "0"}), "unexpected argument");
    for (const char* port : {"65536", "51OO", "80x", ""}) refuses(stock({lines, port}), "port");
    for (const char* ports : {"9-5", "x", "5-", "0-5", "5000,", "1-65536"})
        refuses(stock({lines, "-ports", ports}), "expected a range");
    refuses(stock({lines, "5000", "-ports", "6000-6010"}), "not one of -ports");
    for (const char* no : {"-console", "-cgi", "-suidself", "-home"}) refuses(stock({lines, no}), "is not supported");
    refuses(stock({lines, "-trusted=1"}), "unknown option");
    ends(stock({(tmp / "none" / "no.dmb").string()}), 1, "cannot open file");
    ends(stock({lines, "-cd", "nowhere"}), 1, "cannot make 'nowhere' the working directory");
    {
        Held taken;
        auto open = std::make_unique<Held>();
        const std::string a = std::to_string(taken.port), b = std::to_string(open->port);
        open.reset();
        ends(stock({lines, a}), 1, "port " + a);
        ends(stock({lines, "-ports", a}), 1, "port " + a);
        starts(stock({lines, "-ports", a + "," + b}), "listening on 127.0.0.1:" + b);
    }

    // The secret of a bridge: a file of its owner alone, long enough.
    const std::string secret = (tmp / "secret").string();
    std::ofstream(secret) << std::string(32, 's') << "\n";
    ::chmod(secret.c_str(), 0600);
    starts(with(serve, {"-listen", "127.0.0.1:0", "-bridge-secret", secret}), "may name its players");
    for (const mode_t open : {0640, 0604, 0620}) {
        ::chmod(secret.c_str(), open);
        refuses(with(serve, {"-bridge-secret", secret}), "others can read it");
    }
    ::chmod(secret.c_str(), 0600);
    std::ofstream(secret) << std::string(31, 's') << "\n";
    refuses(with(serve, {"-bridge-secret", secret}), "shorter than 32");
    std::ofstream(secret).flush();
    refuses(with(serve, {"-bridge-secret", secret}), "shorter than 32");
    std::ofstream(secret) << std::string(2000, 's');
    refuses(with(serve, {"-bridge-secret", secret}), "too long");
    refuses(with(serve, {"-bridge-secret", tmp.string()}), "not a file");
    refuses(with(serve, {"-bridge-secret", (tmp / "gone").string()}), "No such file");
    refuses(with(serve, {"-bridge-secret"}), "needs a value");
    refuses(serve, "shorter than 32", {{"WITHIN_BRIDGE_SECRET", "short"}});
    std::ofstream(secret) << std::string(32, 's');
    starts(stock({lines, "-bridge-secret", secret}), "may name its players");
    refuses(stock({lines, "-cd", "..", "-bridge-secret", secret}), "the world can read it");
    fs::rename(secret, tmp / "one" / "elsewhere" / "secret");
    refuses(stock({lines, "-bridge-secret", (tmp / "one" / "elsewhere" / "secret").string()}), "the world can read it");
    fs::create_symlink(tmp / "one" / "elsewhere" / "secret", secret);
    refuses(stock({lines, "-bridge-secret", secret}), "the world can read it");

    // The bridge for players of the SS14 launcher. Its port may be left out, and is not the game's.
    const std::string noBridge = (tmp / "none").string();
    auto ss14 = [&](const Args& a) { return with(stock({lines, "-ss14-bridge", noBridge}), a); };
    for (const Args& a : {Args{"-ss14"}, Args{"-ss14", "5000"}, Args{"-ss14", "5000", "5001"}, Args{"5001", "-ss14"}}) {
        const std::string log = ends(ss14(a), 1, noBridge + "/bin/Bridge.Server/OpenDreamBridgeHost: No such file");
        CHECK_MSG(log.find("ss14/build.sh") != std::string::npos && log.find("memlimit") == std::string::npos, log);
    }
    refuses(ss14({"-ss14", "5000", "5000"}), "-ss14 5000: that is the port of the game");
    refuses(ss14({"5000", "-ss14", "5000"}), "-ss14 5000: that is the port of the game");
    refuses(ss14({"1212", "-ss14"}), "-ss14 1212: that is the port of the game");
    refuses(ss14({"-ss14", "x"}), "port x: expected a whole number");
    for (const char* port : {"0", "70000", "99999999999999999999"})
        refuses(ss14({"-ss14", port}), "-ss14 " + std::string(port) + ": expected a whole number from 1 to 65535");
    refuses(ss14({}), "do nothing without -ss14");
    refuses(stock({lines, "-ss14-wait", "1m"}), "do nothing without -ss14");
    refuses(ss14({"-ss14", "-ss14-wait", "5"}), "-ss14-wait 5: expected a duration");
    refuses(ss14({"-ss14", "-ss14-wait", "11m"}), "-ss14-wait 11m: 10m at most");
    ends(stock({lines, "-ss14"}), 1, fs::path(server).parent_path().string() + "/ss14/bin/Bridge.Server/");
    fs::remove(secret);
    std::ofstream(secret) << std::string(32, 's');
    ::chmod(secret.c_str(), 0600);
    refuses(ss14({"-ss14", "-bridge-secret", secret}), "-ss14 makes a secret of its own");
    refuses(ss14({"-ss14"}), "-ss14 makes a secret of its own", {{"WITHIN_BRIDGE_SECRET", std::string(32, 's')}});

    // The logs.
    for (const std::string& name : {(tmp / "x.log").string(), std::string("../x.log"), std::string("a..b.log")})
        ends(stock({lines, "-log", name}), 1, "only a file in the world's folder");
    ends(stock({lines, "-log", "lines.dmb"}), 1, "a file of the world");
    ends(stock({lines, "-log", "no/such.log"}), 1, "-log no/such.log");
    ends(stock({lines, "-worldlog", (tmp / "no" / "such.log").string()}), 1, "-worldlog");
    starts(stock({lines, "-log", "x.log"}), "params []", tmp / "one" / "x.log");
    starts(stock({lines, "-logself"}), "params []", tmp / "one" / "lines.log");

    for (const char* help : {"-h", "-help", "--help"}) ends({server, help}, 0, "-invisible");
    ends({server, "-help", "dev"}, 0, "-tickmetrics");
    ends({server, "-version"}, 0, "within");

    std::error_code ec;
    fs::remove_all(tmp, ec);
    return tu::finish("options_test");
}
