#include "guard.h"
#include "core/devenv.h"

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <exception>

#if defined(__SANITIZE_ADDRESS__) || defined(WITHIN_NO_SIGNAL_GUARD_BUILD)
#define WITHIN_SIGNAL_GUARD 0
#elif defined(__linux__) && (defined(__GNUC__) || defined(__clang__))
#define WITHIN_SIGNAL_GUARD 1
#else
#define WITHIN_SIGNAL_GUARD 0
#endif

namespace within::vm::guard {

const char* signalName(int sig) {
    switch (sig) {
        case SIGSEGV: return "SIGSEGV";
        case SIGBUS: return "SIGBUS";
        case SIGFPE: return "SIGFPE";
        case SIGILL: return "SIGILL";
        case SIGABRT: return "SIGABRT";
        default: return "signal";
    }
}

#if WITHIN_SIGNAL_GUARD

namespace {

constexpr int kSignals[] = {SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGABRT};
thread_local Scope* tlTop = nullptr;
thread_local bool tlReady = false;
thread_local char tlAltStack[1 << 16];
struct sigaction gOld[32];
std::atomic<bool> gOptIn{[] {
    const char* e = devEnv("WITHIN_SIGNAL_GUARD");
    return e && std::strcmp(e, "1") == 0;
}()};

void onSignal(int sig, siginfo_t* si, void* uc) {
    Scope* s = tlTop;
    if (s) {
        s->sig = sig;
        __builtin_longjmp(s->buf, 1);
    }
    // Not inside a proc: hand it to whatever was installed before, else die by the default action.
    const struct sigaction& o = gOld[sig];
    if (o.sa_flags & SA_SIGINFO) {
        if (o.sa_sigaction) {
            o.sa_sigaction(sig, si, uc);
            return;
        }
    } else if (o.sa_handler != SIG_DFL && o.sa_handler != SIG_IGN && o.sa_handler) {
        o.sa_handler(sig);
        return;
    }
    signal(sig, SIG_DFL);
    if (sig == SIGABRT) raise(sig);
}

void prepareThread() {
    stack_t cur{};
    if (sigaltstack(nullptr, &cur) == 0 && !(cur.ss_flags & SS_DISABLE) && cur.ss_sp) return;  // one is set
    stack_t ss{};
    ss.ss_sp = tlAltStack;
    ss.ss_size = sizeof tlAltStack;
    sigaltstack(&ss, nullptr);
}

}  // namespace

bool enabled() {
    if (tlReady) return true;
    if (!gOptIn.load(std::memory_order_relaxed)) return false;
    prepareThread();
    static std::once_flag installed;
    std::call_once(installed, [] {
        struct sigaction sa{};
        sa.sa_sigaction = onSignal;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
        sigemptyset(&sa.sa_mask);
        for (int sig : kSignals) sigaction(sig, &sa, &gOld[sig]);
    });
    tlReady = true;
    return true;
}

void optIn() { gOptIn.store(true, std::memory_order_relaxed); }

void push(Scope& s) {
    s.prev = tlTop;
    s.sig = 0;
    tlTop = &s;
}

void pop(Scope& s) { tlTop = s.prev; }

#else

bool enabled() { return false; }
void optIn() {}
void push(Scope&) {}
void pop(Scope&) {}

#endif

bool callGuarded(void (*fn)(void*), void* arg, std::string& what) {
    const bool armed = enabled();
    Scope sc;
    volatile bool ok = false;
    if (armed) push(sc);
    int jumped = 0;
    if (armed) jumped = __builtin_setjmp(sc.buf);
    if (!jumped) {
        try {
            fn(arg);
            ok = true;
        } catch (const std::exception& e) { what = std::string("internal error: ") + e.what(); } catch (...) {
            what = "internal error: unknown exception";
        }
    } else {
        what = std::string("internal fault: ") + signalName(sc.sig);
    }
    if (armed) pop(sc);
    return ok;
}

}  // namespace within::vm::guard
