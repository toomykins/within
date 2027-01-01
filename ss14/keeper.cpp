#include "keeper.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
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
#include <vector>

extern char** environ;

namespace within::ss14 {

namespace {

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;
using std::chrono::seconds;

constexpr seconds kPatience{5};      // between asking the bridge to end and ending it
constexpr seconds kLongestWait{60};  // before it is started again
constexpr int kHostFd = 3;           // the bridge's end of its socket
constexpr int kServerFd = 4, kLockFd = 5;
constexpr char kFields = '\0';  // between those of the message of a server that takes over
constexpr const char* kProgram = "bin/Bridge.Server/OpenDreamBridgeHost";

// What a folder of build.sh has to hold, as far as it is worth a look.
constexpr const char* kParts[] = {kProgram,
                                  "bin/Bridge.Server/OpenDreamBridgeHost.dll",
                                  "bin/Bridge.Server/OpenDreamBridge.dll",
                                  "bin/Bridge.Server/Robust.Server.dll",
                                  "bin/Bridge.Server/libfugue_bridge.so",
                                  "bin/Bridge.Server/Content.Client.zip",
                                  "Resources",
                                  "RobustToolbox/Resources",
                                  "dotnet/dotnet",
                                  "dotnet/host/fxr",
                                  "dotnet/shared/Microsoft.NETCore.App"};

std::string incomplete(const std::string& bridge) {
    for (const char* part : kParts) {
        const std::string at = bridge + "/" + part;
        const bool runs = part == kProgram;
        if (access(at.c_str(), runs ? R_OK | X_OK : R_OK) != 0)
            return at + ": " + std::strerror(errno) +
                   ". The bridge for players of the SS14 launcher is not here, or not all of it. "
                   "ss14/build.sh makes the folder " +
                   bridge + "; -ss14-bridge DIR names another one";
    }
    return {};
}

// One folder for each world, by the path it is started with, so that a new version behind the same link is the same game.
std::string dataFor(const std::string& dmb) {
    const char *state = std::getenv("XDG_STATE_HOME"), *home = std::getenv("HOME");
    const std::string root = state && *state == '/' ? std::string(state)
                             : home && *home == '/' ? std::string(home) + "/.local/state"
                                                    : "";
    if (root.empty()) return {};
    const fs::path at = fs::absolute(dmb).lexically_normal();
    uint64_t h = 0xcbf29ce484222325;
    for (unsigned char c : at.string()) h = (h ^ c) * 0x100000001b3;
    char tail[20];
    std::snprintf(tail, sizeof tail, "-%08x", unsigned(h ^ h >> 32));
    return root + "/within/ss14/" + at.stem().string() + tail;
}

std::string makePrivate(const std::string& dir) {
    std::error_code ec;
    fs::create_directories(fs::path(dir).parent_path(), ec);
    if (mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) return dir + ": " + std::strerror(errno);
    struct stat st{};
    if (stat(dir.c_str(), &st) != 0) return dir + ": " + std::strerror(errno);
    if (!S_ISDIR(st.st_mode)) return dir + " is not a folder";
    if (st.st_uid != geteuid()) return dir + " belongs to another user";
    if (st.st_mode & 077) return "others can read " + dir + "; run chmod 700 on it";
    return {};
}

// Where the keeper of a dead server listens. By way of the folder's descriptor, as a socket's path has to be short.
sockaddr_un meeting(int folder) {
    sockaddr_un at{};
    at.sun_family = AF_UNIX;
    std::snprintf(at.sun_path, sizeof at.sun_path, "/proc/self/fd/%d/keeper", folder);
    return at;
}

bool ours(int fd) {
    ucred peer{};
    socklen_t n = sizeof peer;
    return getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &n) == 0 && peer.uid == geteuid();
}

int keeperOf(const std::string& data) {
    const int folder = open(data.c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC);
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    const sockaddr_un at = meeting(folder);
    if (connect(fd, reinterpret_cast<const sockaddr*>(&at), sizeof at) != 0 || !ours(fd)) close(fd), fd = -1;
    close(folder);
    return fd;
}

// Tells whether the files a bridge was started from are still the same.
std::string stamp(const std::string& bridge, const std::string& data) {
    std::string all;
    for (const std::string& f : {bridge + "/" + kProgram, bridge + "/bin/Bridge.Server/OpenDreamBridge.dll",
                                 bridge + "/VERSION", data + "/server_config.toml"}) {
        struct stat st{};
        if (stat(f.c_str(), &st) == 0)
            all += std::to_string(st.st_dev) + " " + std::to_string(st.st_ino) + " " +
                   std::to_string(st.st_mtim.tv_sec) + "." + std::to_string(st.st_mtim.tv_nsec);
        all += "\n";
    }
    return all;
}

// Notes whose the lock is.
void sign(int lock, pid_t server) {
    const std::string pid = std::to_string(server) + "\n";
    if (ftruncate(lock, 0) != 0 || pwrite(lock, pid.data(), pid.size(), 0) < 0) {}
}

// One bridge for each folder: two would give out the same key to different accounts.
std::string claim(Settings& s) {
    const std::string at = s.data + "/lock";
    s.lock = open(at.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (s.lock < 0) return at + ": " + std::strerror(errno);
    const auto until = Clock::now() + kPatience + seconds(2);
    while (flock(s.lock, LOCK_EX | LOCK_NB) != 0) {
        if (errno != EWOULDBLOCK && errno != EINTR) return at + ": " + std::strerror(errno);
        if ((s.old = keeperOf(s.data)) >= 0) {
            close(s.lock);
            s.lock = -1;
            return {};
        }
        if (Clock::now() < until) {
            usleep(50000);
            continue;
        }
        char text[20] = "";
        const int pid = pread(s.lock, text, sizeof text - 1, 0) > 0 ? std::atoi(text) : 0;
        return "another server" + (pid > 0 ? " (process " + std::to_string(pid) + ")" : "") +
               " has its bridge's files in " + s.data +
               ". Each server needs a folder of its own; -ss14-data DIR names another one";
    }
    sign(s.lock, getpid());
    return {};
}

// The process beside the server.
class Keeping {
public:
    Keeping(const Settings& s, int server, pid_t serverPid) : s_(s) {
        const int nothing = open("/dev/null", O_RDWR);
        // Descriptors 0 to 3 are the child's, so nothing of the keeper's own may be among them.
        server = fcntl(server, F_DUPFD_CLOEXEC, kLockFd + 1);
        const int lock = fcntl(s.lock, F_DUPFD_CLOEXEC, kLockFd + 1);
        dup2(nothing, 0);
        dup2(nothing, 1);
        dup2(nothing, kHostFd);
        fcntl(kHostFd, F_SETFD, FD_CLOEXEC);
        server_ = dup3(server, kServerFd, O_CLOEXEC);
        dup3(lock, kLockFd, O_CLOEXEC);
        close_range(kLockFd + 1, ~0u, 0);
        // The socket may stay open in a copy of the server; the process does not.
        serverPidfd_ = int(syscall(SYS_pidfd_open, serverPid, 0));
        if (getppid() != serverPid) _exit(0);

        std::signal(SIGPIPE, SIG_IGN);
        sigset_t taken;
        sigemptyset(&taken);
        for (int sig : {SIGCHLD, SIGTERM, SIGINT, SIGHUP}) sigaddset(&taken, sig);
        sigprocmask(SIG_SETMASK, &taken, nullptr);
        signals_ = signalfd(-1, &taken, SFD_CLOEXEC | SFD_NONBLOCK);
    }

    [[noreturn]] void run() {
        for (;;) {
            if ((ending_ || waiting_) && !child_) quit();
            const auto now = Clock::now();
            if (waiting_ && now >= waitUntil_) {
                say("no other server has come");
                end();
            }
            if (child_ && ending_ && now >= killAt_) {
                say("the bridge does not end; killing it");
                kill(child_, SIGKILL);
                killAt_ = now + kPatience;
            }
            if (!child_ && !ending_ && !address_.empty() && now >= startAt_) launch();

            pollfd p[] = {{signals_, POLLIN, 0},     {ended_ ? -1 : server_, POLLIN, 0},
                          {serverPidfd_, POLLIN, 0}, {output_, POLLIN, 0},
                          {link_, POLLIN, 0},        {meeting_, POLLIN, 0}};
            int wait = -1;
            if (child_ ? ending_ || waiting_ : !address_.empty()) {
                const auto left = (!child_ ? startAt_ : ending_ ? killAt_ : waitUntil_) - Clock::now();
                wait = int(std::max<long long>(0, std::chrono::ceil<milliseconds>(left).count()));
            }
            if (poll(p, std::size(p), wait) < 0) continue;
            if (p[3].revents) readOutput();
            if (p[4].revents) readLink();
            if (p[1].revents || p[2].revents) readServer(p[2].revents);
            if (p[5].revents) meet();
            if (p[0].revents) readSignals();
        }
    }

private:
    // All it has said, for a server that is gone may have said why.
    void readServer(bool gone) {
        for (;;) {
            char buf[4096];
            const ssize_t n = recv(server_, buf, sizeof buf, MSG_DONTWAIT);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0 && errno == EAGAIN && !gone) return;
            if (n <= 0) return serverGone();
            const std::string text(buf + 1, size_t(n - 1));
            if (buf[0] == 'N') {
                name_ = text;
                if (asked_) send("name " + name_ + "\n");
            } else if (buf[0] == 'G') {
                const size_t space = text.rfind(' ');
                address_ = text.substr(0, space);
                port_ = text.substr(space + 1);
                if (asked_) sendGame();
            } else if (buf[0] == 'E') {
                told_ = true;
            }
        }
    }

    void forget(int& fd) {
        if (fd >= 0) close(fd);
        fd = -1;
    }

    void serverGone() {
        ended_ = true;  // the socket stays open, for a server that ends in order waits for its end
        forget(serverPidfd_);
        if (ending_) return;
        if (told_ || !s_.wait || !child_) return end();
        const int folder = open(s_.data.c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC);
        const sockaddr_un at = meeting(folder);
        unlinkat(folder, "keeper", 0);
        meeting_ = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        const bool open =
            bind(meeting_, reinterpret_cast<const sockaddr*>(&at), sizeof at) == 0 && listen(meeting_, 4) == 0;
        const std::string why = std::strerror(errno);
        close(folder);
        if (!open) {
            say("the bridge cannot wait for another server: " + why);
            return end();
        }
        forget(server_);
        waiting_ = true;
        waitUntil_ = Clock::now() + seconds(s_.wait);
        say("the server is gone; the bridge and its players wait " + std::to_string(s_.wait) + " s for another");
    }

    void closeMeeting() {
        if (meeting_ < 0) return;
        unlink((s_.data + "/keeper").c_str());
        forget(meeting_);
    }

    // Another server is there.
    void meet() {
        const int fd = accept4(meeting_, nullptr, nullptr, SOCK_CLOEXEC);
        if (fd < 0) return;
        // What it has to say follows at once
        timeval patience{2, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &patience, sizeof patience);
        char text[8192];
        int fds[2] = {-1, -1};
        alignas(cmsghdr) char more[CMSG_SPACE(sizeof fds)];
        iovec io{text, sizeof text};
        msghdr m{};
        m.msg_iov = &io;
        m.msg_iovlen = 1;
        m.msg_control = more;
        m.msg_controllen = sizeof more;
        const ssize_t n = ours(fd) ? recvmsg(fd, &m, MSG_CMSG_CLOEXEC) : -1;
        if (const cmsghdr* c = n > 0 ? CMSG_FIRSTHDR(&m) : nullptr;
            c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len == CMSG_LEN(sizeof fds))
            std::memcpy(fds, CMSG_DATA(c), sizeof fds);
        std::vector<std::string> f(1);
        for (ssize_t i = 0; i < n; i++)
            if (text[i] == kFields)
                f.emplace_back();
            else
                f.back() += text[i];
        explicit_bzero(text, sizeof text);
        if (f.size() != 8 || f[0] != "T" || fds[0] < 0 || fds[1] < 0) {
            for (int x : {fds[0], fds[1], fd})
                if (x >= 0) close(x);
            return;
        }
        if (std::stoi(f[2]) != s_.port || f[3] != s_.bridge || stamp(s_.bridge, s_.data) != stamp_) {
            dup2(fds[1], 2);
            say("another server is there, with other settings or another bridge; ending this one");
            for (int x : {fds[0], fds[1], fd}) close(x);
            return end();
        }
        if (::send(fd, "+", 1, MSG_NOSIGNAL) != 1) {  // it is gone again
            for (int x : {fds[0], fds[1], fd}) close(x);
            return;
        }
        closeMeeting();
        waiting_ = ended_ = false;
        server_ = fd;
        serverPidfd_ = fds[0];
        dup2(fds[1], 2);
        close(fds[1]);
        explicit_bzero(s_.secret.data(), s_.secret.size());
        s_.secret = f[1];
        s_.wait = std::stoi(f[4]);
        s_.steady = std::stoi(f[5]);
        s_.dates = f[6] == "1";
        s_.quiet = f[7] == "1";
        explicit_bzero(f[1].data(), f[1].size());
        address_.clear();  // until it listens
        ucred peer{};
        socklen_t size = sizeof peer;
        getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &size);
        sign(kLockFd, peer.pid);
        if (asked_) sendSecret();
        if (!s_.quiet) say("kept the bridge of the server before, process " + std::to_string(child_));
    }

    void sendSecret() {
        std::string line = "secret " + s_.secret + "\n";
        send(line);
        explicit_bzero(line.data(), line.size());
    }
    void sendGame() { send("game " + address_ + " " + port_ + "\n"); }

    [[noreturn]] void quit() {
        closeMeeting();
        _exit(0);
    }

    void readSignals() {
        signalfd_siginfo si;
        while (read(signals_, &si, sizeof si) == ssize_t(sizeof si)) {
            if (si.ssi_signo == SIGCHLD)
                reap();
            else
                end();
        }
    }

    void end() {
        if (ending_) return;
        closeMeeting();
        ending_ = true;
        waiting_ = false;
        killAt_ = Clock::now() + kPatience;
        if (!child_) return;
        // Not by a signal if it listens already: who stops a service may have sent it one, and a second ends it at once
        if (asked_)
            send("stop\n");
        else
            kill(child_, SIGTERM);
    }

    void send(const std::string& line) {
        if (link_ >= 0 && ::send(link_, line.data(), line.size(), MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {}
    }

    void readLink() {
        char c;
        const ssize_t n = recv(link_, &c, 1, MSG_DONTWAIT);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n <= 0) {
            close(link_);
            link_ = -1;
        } else if (c == '?' && !asked_) {
            asked_ = true;
            sendSecret();
            if (!address_.empty()) sendGame();
            send("name " + name_ + "\n");
        }
    }

    void readOutput() {
        char buf[16384];
        for (;;) {
            const ssize_t n = read(output_, buf, sizeof buf);
            if (n < 0) return;
            if (n == 0) {
                close(output_);
                output_ = -1;
                return;
            }
            for (char c : std::string_view(buf, size_t(n))) {
                if (c == '\n' || line_.size() >= 3000) takeLine();
                if (c == '\t' || !(static_cast<unsigned char>(c) < 32 || c == 127)) line_ += c;
            }
        }
    }

    void takeLine() {
        // The last words of a bridge that ends: its first fatal error, or else its last one
        if (line_.rfind("[FATL] ", 0) == 0) {
            if (!fatal_) why_ = line_.substr(7);
            fatal_ = true;
        } else if (!fatal_ && line_.rfind("[ERRO] ", 0) == 0) {
            why_ = line_.substr(7);
        }
        if (!line_.empty()) say(line_);
        line_.clear();
    }

    // Never waits: a full pipe or a stopped terminal must not keep the bridge alive.
    void say(const std::string& text) {
        char date[32] = "";
        if (s_.dates) {
            const time_t t = time(nullptr);
            struct tm tmv;
            localtime_r(&t, &tmv);
            std::strftime(date, sizeof date, "%Y/%m/%d %H:%M:%S ", &tmv);
        }
        pollfd p{2, POLLOUT, 0};
        if (poll(&p, 1, 0) != 1 || !(p.revents & POLLOUT)) {
            unsaid_++;
            return;
        }
        std::string all;
        if (unsaid_) all = date + ("ss14: " + std::to_string(unsaid_)) + " lines could not be written\n";
        unsaid_ = 0;
        all += date + ("ss14: " + text) + "\n";
        if (write(2, all.data(), all.size()) < 0) {}
    }

    void launch() {
        std::vector<std::string> args = {s_.bridge + "/" + kProgram, "--config-file", s_.data + "/server_config.toml",
                                         "--data-dir", s_.data + "/server",
                                         // Else a line each time somebody asks for /status
                                         "--loglevel", "statushost.http=Warning"};
        for (const std::string& setting :
             {"net.port=" + std::to_string(s_.port), "bridge.host=" + address_, "bridge.port=" + port_,
              "bridge.state_dir=" + s_.data + "/players", "bridge.keeper=" + std::to_string(kHostFd),
              // Its lines go into the server's log. The file it would write besides is in its own folder
              std::string("log.enabled=false")}) {
            args.push_back("--cvar");
            args.push_back(setting);
        }
        std::vector<std::string> env = {"DOTNET_ROOT=" + s_.bridge + "/dotnet", "DOTNET_EnableDiagnostics=0"};
        for (char** e = environ; *e; e++) {
            const std::string_view one = *e, name = one.substr(0, one.find('='));
            for (const char* kept :
                 {"HOME", "LANG", "LANGUAGE", "PATH", "TMPDIR", "TZ", "USER", "LOGNAME", "SSL_CERT_DIR",
                  "SSL_CERT_FILE", "HTTP_PROXY", "HTTPS_PROXY", "NO_PROXY", "http_proxy", "https_proxy", "no_proxy"})
                if (name == kept) env.emplace_back(one);
            if (name.rfind("LC_", 0) == 0) env.emplace_back(one);
        }
        std::vector<char*> argv, envp;
        for (std::string& a : args) argv.push_back(a.data());
        for (std::string& e : env) envp.push_back(e.data());
        argv.push_back(nullptr);
        envp.push_back(nullptr);

        // The bridge's console, for commands such as bridge_status
        const std::string console = s_.data + "/console";
        mkfifo(console.c_str(), 0600);
        int in = open(console.c_str(), O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        struct stat st{};
        if (in >= 0 && (fstat(in, &st) != 0 || !S_ISFIFO(st.st_mode))) close(in), in = -1;
        if (in < 0) in = open("/dev/null", O_RDONLY | O_CLOEXEC);
        fcntl(in, F_SETFL, fcntl(in, F_GETFL) & ~O_NONBLOCK);

        int out[2] = {-1, -1}, link[2] = {-1, -1};
        const pid_t self = getpid();
        asked_ = fatal_ = false;
        why_.clear();
        startedAt_ = Clock::now();
        stamp_ = stamp(s_.bridge, s_.data);
        if (pipe2(out, O_CLOEXEC) != 0 || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, link) != 0 ||
            (child_ = fork()) < 0) {
            const std::string why = std::strerror(errno);
            for (int fd : {in, out[0], out[1], link[0], link[1]})
                if (fd >= 0) close(fd);
            child_ = 0;
            return again("the bridge cannot be started: " + why);
        }
        if (child_ == 0) {
            prctl(PR_SET_PDEATHSIG, SIGTERM);
            if (getppid() != self) _exit(127);
            std::signal(SIGPIPE, SIG_DFL);
            sigset_t none;
            sigemptyset(&none);
            sigprocmask(SIG_SETMASK, &none, nullptr);
            umask(077);
            if (chdir(s_.data.c_str()) != 0) _exit(127);
            dup2(in, 0);
            dup2(out[1], 1);
            dup2(out[1], 2);
            dup2(link[1], kHostFd);
            execve(argv[0], argv.data(), envp.data());
            const std::string why = std::string("[FATL] ") + argv[0] + ": " + std::strerror(errno) + "\n";
            if (write(2, why.data(), why.size()) < 0) {}
            _exit(127);
        }
        close(in);
        close(out[1]);
        close(link[1]);
        output_ = out[0];
        fcntl(output_, F_SETFL, O_NONBLOCK);
        link_ = link[0];
        if (!s_.quiet) say("started the bridge, process " + std::to_string(child_));
    }

    void reap() {
        int status = 0;
        if (!child_ || waitpid(child_, &status, WNOHANG) != child_) return;
        child_ = 0;
        if (output_ >= 0) readOutput();
        takeLine();
        for (int* fd : {&output_, &link_}) {
            if (*fd >= 0) close(*fd);
            *fd = -1;
        }
        if (ending_) return;
        why_.erase(why_.find_last_not_of(". ") + 1);
        std::string how = WIFSIGNALED(status) ? "by signal " + std::to_string(WTERMSIG(status)) + " (" +
                                                    strsignal(WTERMSIG(status)) + ")"
                                              : "with exit code " + std::to_string(WEXITSTATUS(status));
        how = "the bridge ended " + how + (why_.empty() ? "" : ": " + why_.substr(0, 300));
        if (waiting_)
            say(how);
        else
            again(how);
    }

    void again(const std::string& why) {
        const auto now = Clock::now();
        if (now - startedAt_ >= seconds(s_.steady)) pause_ = seconds(1);
        say(why + ". Starting it again in " + std::to_string(pause_.count()) + " s");
        startAt_ = now + pause_;
        pause_ = std::min(pause_ * 2, kLongestWait);
    }

    Settings s_;
    int server_ = -1, serverPidfd_ = -1, signals_ = -1;
    int meeting_ = -1;    // where the next server comes, while there is none
    bool told_ = false;   // the server was told to end
    bool ended_ = false;  // and has nothing more to say
    bool waiting_ = false;
    Clock::time_point waitUntil_{};
    std::string stamp_;
    std::string address_, port_, name_;  // of the game; the address is empty until it listens
    pid_t child_ = 0;
    int output_ = -1, link_ = -1;
    bool asked_ = false;  // the bridge reads what it is sent
    bool ending_ = false;
    Clock::time_point startedAt_{}, startAt_{}, killAt_{};
    seconds pause_{1};
    std::string line_, why_;
    bool fatal_ = false;
    unsigned long unsaid_ = 0;
};

}  // namespace

std::string prepare(Settings& s, const std::string& dmb) {
    if (s.bridge.empty()) {
        char self[4096];
        const ssize_t n = readlink("/proc/self/exe", self, sizeof self);
        if (n <= 0 || size_t(n) == sizeof self) return "cannot tell where this program is; use -ss14-bridge DIR";
        s.bridge = (fs::path(std::string(self, size_t(n))).parent_path() / "ss14").string();
    }
    s.bridge = fs::absolute(s.bridge).lexically_normal().string();
    if (std::string why = incomplete(s.bridge); !why.empty()) return why;
    if (s.data.empty()) s.data = dataFor(dmb);
    if (s.data.empty()) return "HOME is not set; use -ss14-data DIR to say where the bridge keeps its files";
    s.data = fs::absolute(s.data).lexically_normal().string();
    if (std::string why = makePrivate(s.data); !why.empty()) return why;
    if (std::string why = claim(s); !why.empty()) return why;
    uint8_t raw[32];
    if (getrandom(raw, sizeof raw, 0) != ssize_t(sizeof raw)) return std::string("getrandom: ") + std::strerror(errno);
    for (uint8_t b : raw)
        for (int half : {b >> 4, b & 15}) s.secret += "0123456789abcdef"[half];
    explicit_bzero(raw, sizeof raw);
    return {};
}

std::string Keeper::start(Settings& s) {
    waits_ = s.wait > 0;
    while (s.lock < 0) {
        if (s.old >= 0 && takeOver(s)) return {};
        s.old = -1;
        if (std::string why = claim(s); !why.empty()) return why;
    }
    return leave(s);
}

std::string Keeper::leave(Settings& s) {
    int ends[2];
    if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, ends) != 0) return std::strerror(errno);
    std::fflush(nullptr);
    const pid_t server = getpid();
    pid_ = fork();
    if (pid_ == 0) {
        prctl(PR_SET_DUMPABLE, 0);
        prctl(PR_SET_NAME, "within-ss14");
        setsid();
        for (int sig = 1; sig < NSIG; sig++) std::signal(sig, SIG_DFL);
        Keeping(s, ends[1], server).run();
    }
    const std::string why = pid_ < 0 ? std::strerror(errno) : "";
    close(ends[1]);
    close(s.lock);  // the keeper's from now on
    s.lock = -1;
    fd_ = ends[0];
    return why;
}

// The keeper gets what it needs to know of this server, a descriptor to await its end with, and where it writes to.
bool Keeper::takeOver(Settings& s) {
    std::string text = "T";
    for (const std::string& f : {s.secret, std::to_string(s.port), s.bridge, std::to_string(s.wait),
                                 std::to_string(s.steady), std::to_string(int(s.dates)), std::to_string(int(s.quiet))})
        text += kFields + f;
    const int fds[2] = {int(syscall(SYS_pidfd_open, getpid(), 0)), 2};
    alignas(cmsghdr) char more[CMSG_SPACE(sizeof fds)] = {};
    iovec io{text.data(), text.size()};
    msghdr m{};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    m.msg_control = more;
    m.msg_controllen = sizeof more;
    cmsghdr* c = CMSG_FIRSTHDR(&m);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof fds);
    std::memcpy(CMSG_DATA(c), fds, sizeof fds);
    const bool sent = sendmsg(s.old, &m, MSG_NOSIGNAL) == ssize_t(text.size());
    explicit_bzero(text.data(), text.size());
    close(fds[0]);
    pollfd p{s.old, POLLIN, 0};
    char answer = 0;
    if (sent && poll(&p, 1, 5000) == 1 && recv(s.old, &answer, 1, 0) == 1 && answer == '+') {
        fd_ = s.old;
        return true;
    }
    close(s.old);
    return false;
}

void Keeper::tell(std::string_view message) {
    if (fd_ >= 0 && ::send(fd_, message.data(), message.size(), MSG_NOSIGNAL | MSG_DONTWAIT) < 0) {}
}

void Keeper::serve(const std::string& host, uint16_t port) {
    const std::string at = host == "0.0.0.0" ? "127.0.0.1" : host == "::" ? "::1" : host;
    tell("G" + at + " " + std::to_string(port));
}

void Keeper::worldName(const std::string& name) {
    if (name == name_) return;
    name_ = name;
    std::string line = name.substr(0, 1000);
    std::replace_if(line.begin(), line.end(), [](unsigned char c) { return c < 32; }, ' ');
    tell("N" + line);
}

bool Keeper::gone() const {
    char c;
    const ssize_t n = recv(fd_, &c, 1, MSG_DONTWAIT);
    return n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR);
}

bool Keeper::lost() {
    if (fd_ < 0 || !gone()) return false;
    close(fd_);
    fd_ = -1;
    if (pid_ > 0) waitpid(pid_, nullptr, 0);
    pid_ = -1;
    return true;
}

void Keeper::told() {
    const int before = errno;
    told_ = true;
    tell("E");
    errno = before;
}

void Keeper::stop() {
    if (fd_ < 0) return;
    if (!waits_ || told_) {
        shutdown(fd_, SHUT_WR);
        bool ended = false;
        for (int i = 0; i < 650 && !(ended = gone()); i++) usleep(10000);
        if (ended && pid_ > 0) waitpid(pid_, nullptr, 0);
    }
    close(fd_);
    fd_ = pid_ = -1;
}

}  // namespace within::ss14
