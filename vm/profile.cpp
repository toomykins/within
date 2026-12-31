#include "profile.h"

#include <atomic>
#include <cerrno>
#include <cstring>

#include "interp.h"

#if defined(__linux__) && defined(__GLIBC__) && (defined(__x86_64__) || defined(__aarch64__))
#define WITHIN_PROFILE 1
#include <csignal>
#include <ctime>
#include <execinfo.h>
#include <fcntl.h>
#include <fstream>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>
#endif

namespace within::vm::profile {

namespace {
std::atomic<const Interp*> gIn{nullptr};  // read by the handler, on the thread that sets it
}

#ifdef WITHIN_PROFILE

namespace {

// The file is the magic, then blocks: a kind, a length, that many bytes. All numbers are little-endian.
//   'M' /proc/self/maps, the last one counts    'N' the paths of a world's procs by gid, one to a line
//   'O' lines of an opcode and its name         'S' samples
constexpr char kMagic[] = "WITHINPROFILE 1\n";
constexpr size_t kMagicLen = sizeof kMagic - 1;
constexpr int kFrames = 24;
constexpr int kSkip = 4;  // room for the frames of the handler itself

struct Sample {
    double wall;       // seconds since 1970
    uint64_t cpu;      // of this thread, in nanoseconds
    uint64_t instrs;   // DM instructions run so far
    uint32_t gid;      // the proc's, or kNoProc outside any
    uint32_t ip;       // its instruction, as an index into Code::ins
    uint16_t op, aux;  // and that instruction's opcode and first operand
    uint16_t weight;   // the milliseconds it stands for: 1, and one for each tick of the timer that was missed
    uint16_t world;    // which 'N' block names the proc, from 1
    void* pc[kFrames];
};
static_assert(sizeof(Sample) == 40 + 8 * kFrames);
constexpr uint32_t kNoProc = 0xfffffffe;
constexpr size_t kHeld = 128;

int gFd = -1;
timer_t gTimer;
uint16_t gWorld = 0;
Sample gSamples[kHeld];
size_t gUsed = 0;

int64_t now(clockid_t c) {
    timespec ts;
    clock_gettime(c, &ts);
    return int64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
}

void put(const void* p, size_t n) {
    const char* at = static_cast<const char*>(p);
    while (n) {
        ssize_t w = write(gFd, at, n);
        if (w < 0 && errno == EINTR) continue;
        if (w <= 0) return;
        at += w, n -= size_t(w);
    }
}
void block(uint32_t kind, const void* p, size_t n) {
    const uint32_t head[2] = {kind, uint32_t(n)};
    put(head, sizeof head);
    put(p, n);
}
void block(uint32_t kind, const std::string& s) { block(kind, s.data(), s.size()); }

void flush() {
    if (gUsed) block('S', gSamples, gUsed * sizeof(Sample));
    gUsed = 0;
}

// Runs between any two instructions of the thread, so it only reads what the thread owns. The frame on top may be half
// made or half taken apart, but the frame's proc and code live as long as the program.
void onTimer(int, siginfo_t* si, void* uc) {
    if (gFd < 0) return;
    const int saved = errno;
    Sample& s = gSamples[gUsed];
    std::memset(static_cast<void*>(&s), 0, sizeof s);
    s.wall = double(now(CLOCK_REALTIME)) / 1e9;
    s.cpu = uint64_t(now(CLOCK_THREAD_CPUTIME_ID));
    s.gid = kNoProc;
    s.world = gWorld;
    const int missed = si->si_code == SI_TIMER ? si->si_overrun : 0;
    s.weight = uint16_t(1 + (missed < 0 ? 0 : missed > 60000 ? 60000 : missed));
    if (const Interp* in = gIn.load(std::memory_order_relaxed)) {
        s.instrs = in->stats.instrs;
        const Task* t = in->curTask;
        const Frame* f = t ? t->top : nullptr;
        const Code* c = f ? f->code : nullptr;
        const uint32_t ip = f ? f->ip : 0;
        if (c && f->proc) {
            s.gid = f->proc->gid;
            if (ip && ip <= c->ins.size()) {
                const Ins& i = c->ins[ip - 1];
                s.ip = ip - 1, s.op = i.op, s.aux = i.aux;
            }
        }
    }
    void* all[kFrames + kSkip];
    const int n = backtrace(all, kFrames + kSkip);
#ifdef __x86_64__
    void* pc = reinterpret_cast<void*>(static_cast<ucontext_t*>(uc)->uc_mcontext.gregs[REG_RIP]);
#else
    void* pc = reinterpret_cast<void*>(static_cast<ucontext_t*>(uc)->uc_mcontext.pc);
#endif
    int k = 0;
    while (k < n && all[k] != pc) ++k;
    if (k == n)
        s.pc[0] = pc;
    else
        for (int j = 0; j < kFrames && k + j < n; ++j) s.pc[j] = all[k + j];
    if (++gUsed == kHeld) flush();
    errno = saved;
}

// Keeps the timer's signal out while this thread writes a block of its own.
struct Hold {
    sigset_t old;
    Hold() {
        sigset_t s;
        sigemptyset(&s);
        sigaddset(&s, SIGPROF);
        pthread_sigmask(SIG_BLOCK, &s, &old);
    }
    ~Hold() { pthread_sigmask(SIG_SETMASK, &old, nullptr); }
};

void putMaps() {
    std::ifstream f("/proc/self/maps");
    block('M', std::string(std::istreambuf_iterator<char>(f), {}));
}

void putNames() {
    std::string s;
    for (const auto& p : gIn.load()->prog.procs) s += p->path + '\n';
    flush();
    block('N', s);
    ++gWorld;
}

}  // namespace

bool start(const std::string& path, std::string& err) {
    if (gFd >= 0) {
        err = "a profile is already being taken";
        return false;
    }
    int fd = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (fd < 0) {
        err = path + ": " + std::strerror(errno);
        return false;
    }
    char head[kMagicLen];
    struct stat st{};
    fstat(fd, &st);
    if (!S_ISREG(st.st_mode) || (st.st_size > 0 && (read(fd, head, kMagicLen) != ssize_t(kMagicLen) ||
                                                    std::memcmp(head, kMagic, kMagicLen) != 0))) {
        close(fd);
        err = path + " exists and is no profile";
        return false;
    }
    if (ftruncate(fd, 0) != 0 || lseek(fd, 0, SEEK_SET) != 0) {
        err = path + ": " + std::strerror(errno);
        close(fd);
        return false;
    }
    gFd = fd;
    gWorld = 0;
    gUsed = 0;
    put(kMagic, kMagicLen);
    std::string ops;
    for (uint32_t op = 0; op < 0x200; ++op)
        if (Interp::dispatched(uint16_t(op))) ops += std::to_string(op) + ' ' + Interp::opName(uint16_t(op)) + '\n';
    block('O', ops);
    putMaps();
    if (gIn.load()) putNames();
    void* warm[4];
    backtrace(warm, 4);  // loads the unwinder now, so that the handler never allocates
    struct sigaction sa{};
    sa.sa_sigaction = onTimer;
    sa.sa_flags = SA_RESTART | SA_SIGINFO;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGPROF, &sa, nullptr);
    sigevent ev{};
    ev.sigev_notify = SIGEV_THREAD_ID;
    ev.sigev_signo = SIGPROF;
#ifdef sigev_notify_thread_id
    ev.sigev_notify_thread_id = pid_t(syscall(SYS_gettid));
#else
    ev._sigev_un._tid = pid_t(syscall(SYS_gettid));
#endif
    const itimerspec each{{0, 1000000}, {0, 1000000}};
    if (timer_create(CLOCK_THREAD_CPUTIME_ID, &ev, &gTimer) != 0) {
        err = std::string("no CPU timer: ") + std::strerror(errno);
        close(gFd);
        gFd = -1;
        return false;
    }
    timer_settime(gTimer, 0, &each, nullptr);
    return true;
}

void stop() {
    if (gFd < 0) return;
    timer_delete(gTimer);
    Hold h;
    flush();
    putMaps();  // with the libraries loaded since
    close(gFd);
    gFd = -1;
}

void attach(const Interp* in) {
    gIn = in;
    if (gFd < 0) return;
    Hold h;
    putNames();
}

#else

bool start(const std::string&, std::string& err) {
    err = "this build cannot take a profile";
    return false;
}
void stop() {}
void attach(const Interp* in) { gIn = in; }

#endif

void detach(const Interp* in) {
    if (gIn.load() == in) gIn = nullptr;
}

}  // namespace within::vm::profile
