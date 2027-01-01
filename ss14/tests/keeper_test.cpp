// The keeper of the bridge, with this program in the place of the bridge's own.
#include "../keeper.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>

namespace fs = std::filesystem;
using namespace within::ss14;

namespace {

int failed = 0;
void check(bool ok, const std::string& what) {
    failed += !ok;
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
}

std::string slurp(const fs::path& p) {
    std::ifstream f(p);
    return {std::istreambuf_iterator<char>(f), {}};
}

bool until(const std::function<bool()>& f, int ms = 5000) {
    for (int i = 0; i < ms / 10; i++) {
        if (f()) return true;
        usleep(10000);
    }
    return f();
}

// What the keeper starts: it writes what it is told to <data>/heard, and ends as the file <data>/how says.
int bridge(int argc, char** argv) {
    std::string args;
    for (int i = 1; i < argc; i++) args += std::string(argv[i]) + " ";
    std::ofstream heard("heard", std::ios::app);
    heard << "start " << args << (std::getenv("LD_LIBRARY_PATH") ? "unclean" : "clean") << std::endl;
    const std::string how = slurp("how");
    if (how == "fail") {
        std::puts("[FATL] net: The port is in use.\n[FATL] root: Can not start server");
        return 0;
    }
    if (how == "deaf") signal(SIGTERM, SIG_IGN);
    if (write(3, "?", 1) != 1) return 1;
    std::puts("[INFO] root: up\x1b[31m");
    std::fflush(stdout);
    char c;
    std::string line;
    while (read(3, &c, 1) == 1) {
        if (c != '\n') {
            line += c;
            continue;
        }
        heard << line << std::endl;
        if (line == "stop" && how != "deaf") return 0;
        if (line == "name die") raise(SIGKILL);
        line.clear();
    }
    heard << "end" << std::endl;
    return 0;
}

size_t count(const std::string& in, const std::string& what) {
    size_t n = 0;
    for (size_t at = 0; (at = in.find(what, at)) != std::string::npos; at += what.size()) n++;
    return n;
}

// Runs `play` with a keeper in a process of its own, as the server, and gives what the keeper wrote.
struct Run {
    fs::path root, data, err;
    Settings settings;
    Run(const fs::path& at) : root(at), data(at / "data"), err(at / "err") {
        fs::remove_all(data);
        fs::remove(err);
        settings.bridge = (at / "bridge").string();
        settings.data = data.string();
        settings.dates = false;
    }
    std::string said() const { return slurp(err); }
    std::string heard() const { return slurp(data / "heard"); }
    // The server's process, whose end the caller awaits.
    pid_t serve(const std::function<void(Keeper&)>& play) {
        const pid_t server = fork();
        if (server) {
            for (int* fd : {&settings.lock, &settings.old}) {
                if (*fd >= 0) close(*fd);
                *fd = -1;
            }
            return server;
        }
        dup2(open(err.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0600), 2);
        setenv("LD_LIBRARY_PATH", "/nowhere", 1);
        {
            Keeper k;
            if (!k.start(settings).empty()) _exit(9);
            play(k);
        }
        _exit(0);
    }
    int wait(pid_t server) {
        int status = 0;
        waitpid(server, &status, 0);
        return status;
    }
};

std::string secretOf(const std::string& heard) {
    const size_t at = heard.find("secret ");
    return at == std::string::npos ? "" : heard.substr(at + 7, heard.find('\n', at) - at - 7);
}

}  // namespace

int main(int argc, char** argv) {
    if (fs::path(argv[0]).filename() == "OpenDreamBridgeHost") return bridge(argc, argv);
    setvbuf(stdout, nullptr, _IOLBF, 0);

    const fs::path tmp = fs::temp_directory_path() / ("within_keeper_test_" + std::to_string(getpid()));
    const fs::path host = tmp / "bridge/bin/Bridge.Server";
    fs::create_directories(host);
    Settings s;
    s.bridge = (tmp / "bridge").string();
    s.data = (tmp / "data").string();
    std::string why = prepare(s, "/x/world.dmb");
    check(why.find("OpenDreamBridgeHost") != std::string::npos && why.find("build.sh") != std::string::npos,
          "a folder without the program: " + why);
    fs::copy_file("/proc/self/exe", host / "OpenDreamBridgeHost");
    for (const char* f : {"OpenDreamBridgeHost.dll", "OpenDreamBridge.dll", "Robust.Server.dll", "Content.Client.zip"})
        std::ofstream(host / f) << "x";
    for (const char* d :
         {"Resources", "RobustToolbox/Resources", "dotnet/host/fxr", "dotnet/shared/Microsoft.NETCore.App"})
        fs::create_directories(tmp / "bridge" / d);
    std::ofstream(tmp / "bridge/dotnet/dotnet") << "x";
    why = prepare(s, "/x/world.dmb");
    check(why.find("libfugue_bridge.so") != std::string::npos, "or without its library: " + why);
    std::ofstream(host / "libfugue_bridge.so") << "x";
    why = prepare(s, "/x/world.dmb");
    struct stat st{};
    check(why.empty() && stat(s.data.c_str(), &st) == 0 && (st.st_mode & 0777) == 0700 && s.secret.size() == 64,
          "a whole one, a folder for the data and a secret: " + why);
    Settings t = s;
    t.secret.clear();
    auto since = std::chrono::steady_clock::now();
    auto seconds = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count(); };
    why = prepare(t, "/x/world.dmb");
    check(why.find(s.data) != std::string::npos && why.find("-ss14-data") != std::string::npos &&
              why.find("(process " + std::to_string(getpid()) + ")") != std::string::npos && seconds() > 6 &&
              seconds() < 9,
          "a second server does not get the folder: " + why);
    close(t.lock);
    close(s.lock);
    since = std::chrono::steady_clock::now();
    check(prepare(t, "/x/world.dmb").empty() && t.secret != s.secret && seconds() < 1,
          "the next one does, with another secret");
    close(t.lock);
    chmod(s.data.c_str(), 0750);
    check(prepare(t, "/x/world.dmb").find("others can read") != std::string::npos, "not in a folder others can read");
    setenv("XDG_STATE_HOME", (tmp / "state").c_str(), 1);
    std::string at[3];
    const char* worlds[] = {"/x/world.dmb", "/y/../x/world.dmb", "/y/world.dmb"};
    for (int i = 0; i < 3; i++) {
        Settings d;
        d.bridge = s.bridge;
        prepare(d, worlds[i]);
        at[i] = d.data;
    }
    check(at[0].rfind((tmp / "state/within/ss14/world-").string(), 0) == 0 && at[0] == at[1] && at[0] != at[2],
          "a folder for each world: " + at[0]);

    Run run(tmp);
    auto ready = [&](const std::string& mode, int steady = 300) {
        run = Run(tmp);
        run.settings.secret.clear();
        run.settings.steady = steady;
        const std::string wrong = prepare(run.settings, "/x/world.dmb");
        if (!wrong.empty()) check(false, wrong);
        std::ofstream(run.data / "how") << mode;
    };
    // The next server with the same folder
    auto another = [&] {
        run.settings.secret.clear();
        run.err += "2";
        const std::string wrong = prepare(run.settings, "/x/world.dmb");
        if (!wrong.empty()) check(false, wrong);
        return run.settings.old >= 0;
    };

    ready("");
    pid_t server = run.serve([&](Keeper& k) {
        k.worldName("One");
        usleep(300000);
        k.serve("0.0.0.0", 5000);
        until([&] { return run.heard().find("name One\n") != std::string::npos; });
        k.worldName("Two\nlines");
        k.worldName("Two\nlines");
        until([&] { return run.heard().find("name Two") != std::string::npos; });
        if (k.lost()) _exit(8);
    });
    check(run.wait(server) == 0, "a server that ends in order");
    std::string heard = run.heard();
    check(secretOf(heard) == run.settings.secret, "the bridge gets the secret when it asks");
    check(heard.find("bridge.host=127.0.0.1 ") != std::string::npos &&
              heard.find("bridge.port=5000 ") != std::string::npos,
          "and the place of the game, here for one on every address");
    check(heard.find(run.settings.secret) == heard.find("secret ") + 7 && heard.find(" clean\n") != std::string::npos,
          "but not on its command line; and a clean environment");
    check(count(heard, "name Two lines\n") == 1 && heard.ends_with("stop\n"),
          "each name of the world once, and the end");
    check(run.said().find("ss14: [INFO] root: up[31m\n") != std::string::npos,
          "its lines are passed on, without control characters");

    ready("");
    server = run.serve([&](Keeper& k) {
        k.serve("::1", 5000);
        until([&] { return run.heard().find("name ") != std::string::npos; });
        k.worldName("die");
        until([&] { return count(run.said(), "started the bridge") == 2; });
        k.worldName("alive");
        until([&] { return run.heard().find("name alive") != std::string::npos; });
        kill(getpid(), SIGKILL);
    });
    run.wait(server);
    check(run.said().find("the bridge ended by signal 9 (Killed). Starting it again in 1 s") != std::string::npos,
          "a bridge that dies is started again");
    check(until([&] { return run.heard().ends_with("stop\n"); }), "a server that is killed ends it too");

    ready("fail");
    server = run.serve([&](Keeper& k) {
        k.serve("::", 5000);
        until([&] { return count(run.said(), "again in") == 3; }, 8000);
    });
    run.wait(server);
    check(count(run.said(), "exit code 0: net: The port is in use. Starting it again in 1 s") == 1 &&
              run.said().find("in use. Starting it again in 4 s") != std::string::npos &&
              count(run.heard(), "start ") == 3,
          "one that cannot start: why, and longer and longer pauses");

    ready("fail", 0);
    server = run.serve([&](Keeper& k) {
        k.serve("::", 5000);
        until([&] { return count(run.said(), "again in 1 s") == 3; }, 8000);
    });
    run.wait(server);
    check(count(run.said(), "again in 1 s") == 3, "a short pause after one that ran well");

    ready("deaf");
    server = run.serve([&](Keeper& k) {
        k.serve("::", 5000);
        until([&] { return run.heard().find("name ") != std::string::npos; });
    });
    const auto began = std::chrono::steady_clock::now();
    run.wait(server);
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    check(took > 4 && took < 6.4 && run.said().find("killing it") != std::string::npos,
          "one that does not end is killed");

    // The server's log is a pipe nobody reads
    ready("");
    int full[2];
    if (pipe(full) != 0) return 1;
    server = fork();
    if (server == 0) {
        fcntl(full[1], F_SETFL, O_NONBLOCK);
        const std::string much(4096, 'x');
        while (write(full[1], much.data(), much.size()) > 0) {}
        dup2(full[1], 2);
        Keeper k;
        k.start(run.settings);
        k.serve("::", 5000);
        until([&] { return run.heard().find("name ") != std::string::npos; });
        _exit(0);
    }
    run.wait(server);
    check(until([&] { return run.heard().ends_with("stop\n"); }), "nor does a log that is stuck hold it up");

    // A bridge that waits for another server
    auto serves = [&](const std::string& name, bool told) {
        return run.serve([&run, name, told](Keeper& k) {
            k.serve("::", 5000);
            k.worldName(name);
            until([&] { return run.heard().find("name " + name + "\n") != std::string::npos; });
            if (told) k.told();
            kill(getpid(), SIGKILL);
        });
    };
    ready("");
    run.settings.wait = 30;
    run.wait(serves("One", false));
    check(until([&] { return run.said().find("wait 30 s for another") != std::string::npos; }) &&
              !run.heard().ends_with("stop\n"),
          "a server that is killed, with -ss14-wait: the bridge waits");
    std::string before = run.settings.secret;
    check(another(), "the next server finds its keeper");
    run.wait(serves("Two", false));
    heard = run.heard();
    check(
        count(heard, "start ") == 1 && run.settings.secret != before &&
            heard.find("name One\nsecret " + run.settings.secret + "\ngame ::1 5000\nname Two\n") != std::string::npos,
        "takes the bridge over, with a new secret and address");
    check(until([&] { return run.said().find("wait 30 s for another") != std::string::npos; }) &&
              run.said().find("ss14: kept the bridge") != std::string::npos,
          "and has the keeper's lines from then on");
    check(another(), "so does a third");
    run.wait(serves("Three", true));
    check(until([&] { return run.heard().ends_with("name Three\nstop\n"); }) &&
              run.said().find("for another") == std::string::npos,
          "one that was told to end leaves nothing, even if it is killed then");

    ready("");
    run.settings.wait = 1;
    run.wait(serves("One", false));
    since = std::chrono::steady_clock::now();
    check(until([&] { return run.heard().ends_with("stop\n"); }) && seconds() < 3 &&
              run.said().find("no other server has come") != std::string::npos,
          "nor does one after which no other comes");

    ready("");
    run.settings.wait = 30;
    run.wait(serves("One", false));
    until([&] { return run.said().find("for another") != std::string::npos; });
    another();
    run.settings.port++;
    run.wait(serves("Two", true));
    until([&] { return run.heard().ends_with("name Two\nstop\n"); });
    heard = run.heard();
    check(count(heard, "start ") == 2 && heard.find("name One\nstop\nstart ") != std::string::npos,
          "a server with other settings starts a bridge of its own");

    fs::remove_all(tmp);
    std::printf("%s\n", failed ? "FAILED" : "PASS");
    return failed != 0;
}
