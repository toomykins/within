#include "bigstack.h"

#include <algorithm>
#include <exception>

#if defined(__linux__) && !defined(__SANITIZE_ADDRESS__) && !defined(WITHIN_NO_SIGNAL_GUARD_BUILD)
#include <sys/mman.h>
#include <ucontext.h>
#define WITHIN_BIG_STACK 1
#else
#define WITHIN_BIG_STACK 0
#endif

namespace within::vm {

bool bigStackAvailable() { return WITHIN_BIG_STACK != 0; }

#if WITHIN_BIG_STACK

namespace {

constexpr size_t kMaxStack = size_t(2) << 30;  // address space only: pages are touched as the recursion goes

struct Job {
    void (*fn)(void*);
    void* arg;
    std::exception_ptr err;
    ucontext_t back;
};
thread_local Job* tlJob = nullptr;

void entry() {
    Job* j = tlJob;
    try {
        j->fn(j->arg);
    } catch (...) { j->err = std::current_exception(); }
}

// One mapping per thread, grown on demand and kept: a replace over a long text calls in once per match.
thread_local void* tlMem = nullptr;
thread_local size_t tlSize = 0;

}  // namespace

bool runOnBigStack(size_t bytes, void (*fn)(void*), void* arg) {
    if (bytes > kMaxStack) return false;
    if (tlSize < bytes) {
        if (tlMem) munmap(tlMem, tlSize);
        tlMem = nullptr;
        tlSize = 0;
        size_t want = std::max<size_t>(bytes, size_t(64) << 20);
        void* m =
            mmap(nullptr, want, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_STACK, -1, 0);
        if (m == MAP_FAILED) return false;
        tlMem = m;
        tlSize = want;
    }
    Job job{fn, arg, nullptr, {}};
    Job* prev = tlJob;
    tlJob = &job;
    ucontext_t ctx;
    getcontext(&ctx);
    ctx.uc_stack.ss_sp = tlMem;
    ctx.uc_stack.ss_size = tlSize;
    ctx.uc_link = &job.back;
    makecontext(&ctx, entry, 0);
    swapcontext(&job.back, &ctx);
    tlJob = prev;
    if (bytes > (size_t(1) << 24)) madvise(tlMem, tlSize, MADV_DONTNEED);  // do not keep a big recursion resident
    if (job.err) std::rethrow_exception(job.err);
    return true;
}

#else

bool runOnBigStack(size_t, void (*)(void*), void*) { return false; }

#endif

}  // namespace within::vm
