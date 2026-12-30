// Runs a server for a test and reads what it prints.
#pragma once
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

struct Daemon {
    pid_t pid = -1;
    int out = -1;
    std::string log;

    // args[0] is the program; `env` is added to this process's environment.
    bool start(const std::vector<std::string>& args, const std::vector<std::pair<std::string, std::string>>& env = {}) {
        int p[2];
        if (::pipe(p) != 0) return false;
        std::vector<char*> argv;
        for (const std::string& a : args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        pid = ::fork();
        if (pid == 0) {
            for (const auto& kv : env) ::setenv(kv.first.c_str(), kv.second.c_str(), 1);
            ::dup2(p[1], 1);
            ::dup2(p[1], 2);
            ::close(p[0]);
            ::close(p[1]);
            ::execv(argv[0], argv.data());
            ::_exit(127);
        }
        ::close(p[1]);
        out = p[0];
        return pid > 0;
    }
    // Reads the output until it holds `want`, or to its end when `want` is empty.
    bool waitLog(const std::string& want, int ms = 15000) {
        using Clock = std::chrono::steady_clock;
        auto end = Clock::now() + std::chrono::milliseconds(ms);
        while (want.empty() || log.find(want) == std::string::npos) {
            int left = int(std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count());
            pollfd pf{out, POLLIN, 0};
            if (left <= 0 || ::poll(&pf, 1, left) <= 0) return false;
            char buf[4096];
            ssize_t n = ::read(out, buf, sizeof buf);
            if (n <= 0) return want.empty();
            log.append(buf, size_t(n));
        }
        return true;
    }
    // The wait status after the program ended on its own, or -1 when it did not within ten seconds.
    int wait() {
        int st = 0;
        for (int i = 0; i < 1000; i++) {
            if (::waitpid(pid, &st, WNOHANG) == pid) {
                pid = -1;
                return st;
            }
            ::usleep(10000);
        }
        return -1;
    }
    int stop() {
        ::kill(pid, SIGTERM);
        return wait();
    }
    ~Daemon() {
        if (pid > 0) {
            ::kill(pid, SIGKILL);
            ::waitpid(pid, nullptr, 0);
        }
        if (out >= 0) ::close(out);
    }
};
