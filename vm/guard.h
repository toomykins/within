// The last line of defence at the proc-execution boundary: a fatal signal raised while a task runs is turned
// into a jump back to Interp::run(), which kills the faulting proc as a runtime error. Exceptions need no help
// (run() catches them); this covers what C++ cannot throw: SIGSEGV, SIGBUS, SIGFPE, SIGILL and SIGABRT from
// libc. Off unless WITHIN_SIGNAL_GUARD=1 (or optIn()): a longjmp past a libc abort keeps running on a heap libc
// found corrupt, and it would swallow vmrun's watchdog SIGABRT and crash dump. Sanitizer builds never install it.
#pragma once
#include <string>
#include <type_traits>

namespace within::vm::guard {

struct Scope {
    void* buf[5];  // __builtin_setjmp buffer
    Scope* prev;
    int sig;
};

// True when signals are being caught on this thread (installs the handlers on first use).
bool enabled();
// Turns the guard on for this process (WITHIN_SIGNAL_GUARD=1 does the same at start-up).
void optIn();
// Links `s` as the innermost scope of this thread, and unlinks it.
void push(Scope& s);
void pop(Scope& s);
const char* signalName(int sig);

// Runs fn(arg) behind the same net: true when it returned, false with `what` set when an exception or a fatal
// signal cut it short. For native work on DM-derived state outside a proc (the scheduler, a client's frame).
bool callGuarded(void (*fn)(void*), void* arg, std::string& what);

template <class F>
bool guarded(F&& f, std::string& what) {
    return callGuarded([](void* p) { (*static_cast<std::remove_reference_t<F>*>(p))(); }, &f, what);
}

}  // namespace within::vm::guard
