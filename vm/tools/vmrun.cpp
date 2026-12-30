#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <climits>
#include <csignal>
#include <execinfo.h>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>
#include <string>
#include <vector>

#include "core/devenv.h"
#include "interp.h"
#include "memcap.h"
#include "ops.h"
#include "options.h"
#include "text.h"
#include "program.h"
#include "security.h"
#include "ss13.h"
#ifdef WITHIN_HAVE_JPEG
#include "jpeg/jpeg.h"
#endif
#ifdef WITHIN_HAVE_NETCLIENT
#include "netclient/netclient.h"
#endif
#ifdef WITHIN_HAVE_SQLITE
#include "sqlitedb/sqlitedb.h"
#endif

using namespace within;

namespace {

vm::Interp* gInterp = nullptr;

// A crash in the engine names the DM proc that was running and the native frames, then exits.
void onCrash(int sig) {
    char head[64];
    int n = std::snprintf(head, sizeof head, "\nvmrun: signal %d\n", sig);
    if (n > 0 && write(2, head, static_cast<size_t>(n)) < 0) {}
    void* frames[48];
    int depth = backtrace(frames, 48);
    backtrace_symbols_fd(frames, depth, 2);
    if (gInterp && gInterp->curTask && gInterp->curTask->top) {
        const vm::Frame* top = gInterp->curTask->top;
        if (top->code && top->ip < top->code->ins.size()) {
            char at[96];
            int m = std::snprintf(at, sizeof at, "vmrun: ip=%u op=%#x aux=%u a=%u\n", top->ip,
                                  unsigned(top->code->ins[top->ip].op), unsigned(top->code->ins[top->ip].aux),
                                  unsigned(top->code->ins[top->ip].a));
            if (m > 0 && write(2, at, static_cast<size_t>(m)) < 0) {}
        }
        std::string t = gInterp->traceBlock(gInterp->curTask->top, "crash");
        if (write(2, t.data(), t.size()) < 0) {}
    }
    std::fflush(stdout);
    _exit(128 + sig);
}

void installCrashHandler() {
    static char altstack[1 << 16];
    stack_t ss{};
    ss.ss_sp = altstack;
    ss.ss_size = sizeof altstack;
    sigaltstack(&ss, nullptr);
    struct sigaction sa{};
    sa.sa_handler = onCrash;
    sa.sa_flags = SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&sa.sa_mask);
    for (int sig : {SIGSEGV, SIGBUS, SIGFPE, SIGABRT, SIGILL}) sigaction(sig, &sa, nullptr);
}

// -profile FILE: a SIGPROF sample every millisecond of CPU, six return addresses each, written at exit as
// "base <load address>" then one "S pc pc ..." line per sample. Resolve with addr2line against the binary
// (pc - base). A diagnostic: perf is not always available.
struct Sampler {
    static constexpr size_t kMax = 400000;
    std::vector<void*> pcs;
    std::atomic<size_t> n{0};
    std::string path;
};
Sampler* gSampler = nullptr;

void onProf(int) {
    Sampler* s = gSampler;
    if (!s) return;
    size_t i = s->n.fetch_add(1, std::memory_order_relaxed);
    if (i >= Sampler::kMax) return;
    void* buf[8];
    int got = backtrace(buf, 8);
    for (int k = 0; k < 6; ++k) s->pcs[i * 6 + size_t(k)] = k + 2 < got ? buf[k + 2] : nullptr;
}

void startSampler(const char* path) {
    static Sampler s;
    s.path = path;
    s.pcs.assign(Sampler::kMax * 6, nullptr);
    void* warm[8];
    backtrace(warm, 8);  // loads libgcc now, not inside the handler
    gSampler = &s;
    struct sigaction sa{};
    sa.sa_handler = onProf;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGPROF, &sa, nullptr);
    itimerval tv{{0, 1000}, {0, 1000}};
    setitimer(ITIMER_PROF, &tv, nullptr);
}

void writeSampler() {
    if (!gSampler) return;
    itimerval off{};
    setitimer(ITIMER_PROF, &off, nullptr);
    Sampler* s = gSampler;
    gSampler = nullptr;
    FILE* f = std::fopen(s->path.c_str(), "w");
    if (!f) return;
    std::ifstream maps("/proc/self/maps");
    std::string line;
    std::getline(maps, line);  // the first mapping of the executable
    std::fprintf(f, "base %s\n", line.substr(0, line.find('-')).c_str());
    size_t n = std::min(s->n.load(), Sampler::kMax);
    for (size_t i = 0; i < n; ++i) {
        std::fputs("S", f);
        for (int k = 0; k < 6; ++k) std::fprintf(f, " %p", s->pcs[i * 6 + size_t(k)]);
        std::fputc('\n', f);
    }
    std::fclose(f);
}

// User plus system CPU of this process: steadier than wall time on a shared box.
double cpuSeconds() {
    struct rusage ru;
    getrusage(RUSAGE_SELF, &ru);
    return double(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) + double(ru.ru_utime.tv_usec + ru.ru_stime.tv_usec) / 1e6;
}

long rssKb() {
    std::ifstream f("/proc/self/statm");
    long total = 0, res = 0;
    f >> total >> res;
    return res * 4;
}

}  // namespace

constexpr const char* kUsage =
    "usage: within_vmrun [options] world.dmb\n"
    "  -ultrasafe | -safe | -trusted   what the world may touch (default -ultrasafe)\n"
    "  -ticks N, -seconds S, -worldtime T, -memlimit auto|off|NN%|SIZE   when to stop\n"
    "  -stats, -tickstats, -tasks, -rss S, -count TEXT, -profile FILE    what to report\n"
    "  -login KEY, -ready              connect a client without a wire\n"
    "  -dis PATH, -vars                print a proc's instructions, or the types' variables, and stop\n"
    "  -boot                           the default action; accepted and ignored\n";

int main(int argc, char** argv) {
#ifdef WITHIN_HAVE_JPEG
    jpeg::install();
#endif
    Options opt("within_vmrun", kUsage, argc, argv);
    int64_t ticks = 100000;
    bool stats = false, vars = false, tasksAtEnd = false, tickStats = false;
    std::vector<std::string>
        dis;  // -dis PATH: print the instruction stream of procs with that path; -dis @TYPE its init thunk
    double seconds = 0, rssEvery = 0, stopWorldTime = 0;
    std::vector<std::string> logins, counts;
    std::string memLimitSpec = "auto";
    bool declareReady = false;
    const char* path = nullptr;
    const char* profilePath = nullptr;
    vm::SecurityLevel security = vm::SecurityLevel::Ultrasafe;
    while (opt.next()) {
        if (opt.value("-ticks"))
            ticks = opt.whole(0, INT64_MAX);
        else if (opt.value("-seconds"))
            seconds = opt.number();
        else if (opt.value("-rss"))
            rssEvery = opt.number();
        else if (opt.value("-worldtime"))
            stopWorldTime = opt.number();
        else if (opt.value("-login"))
            logins.push_back(opt.text());
        else if (opt.value("-count"))
            counts.push_back(opt.text());
        else if (opt.value("-memlimit"))
            memLimitSpec = opt.text();
        else if (vm::parseSecurityFlag(opt.arg(), security))
            ;
        else if (opt.flag("-ready"))
            declareReady = true;
        else if (opt.value("-profile"))
            profilePath = opt.text();
        else if (opt.flag("-stats"))
            stats = true;
        else if (opt.flag("-tickstats"))
            tickStats = true;
        else if (opt.flag("-tasks"))
            tasksAtEnd = true;
        else if (opt.flag("-vars"))
            vars = true;
        else if (opt.value("-dis"))
            dis.push_back(opt.text());
        else if (opt.flag("-boot"))
            ;
        else if (opt.isOption() || path)
            opt.unknown();
        else
            path = opt.arg();
    }
    if (!path) opt.fail("no world given");
    std::string worldPath;  // kept for the run: the load below happens after the chdir
    {
        if (char* rp = realpath(path, nullptr)) {
            worldPath = rp;
            std::free(rp);
            path = worldPath.c_str();
        }
        std::string dir(path);
        size_t slash = dir.rfind('/');
        if (slash != std::string::npos && chdir(dir.substr(0, slash == 0 ? 1 : slash).c_str()) != 0)
            std::fprintf(stderr, "chdir %s failed\n", dir.c_str());
    }
    uint64_t memLimit = 0;
    {
        std::string merr;
        if (!vm::parseMemLimit(memLimitSpec, memLimit, merr)) {
            std::fprintf(stderr, "%s\n", merr.c_str());
            return 2;
        }
    }
    std::string err;
    vm::MemPhases phases;
    phases.start = vm::mallocInUse();
    auto d = dmb::Dmb::load(path, &err);
    phases.afterLoad = vm::mallocInUse();
    if (!d) {
        std::fprintf(stderr, "load %s: %s\n", path, err.c_str());
        return 1;
    }
    if (!dis.empty()) {
        auto show = [&](const dmb::Proc& p, const char* head) {
            std::printf("%s\n", head);
            for (const auto& in : d->instrs(p)) {
                std::printf("I %d %04x %s", in.pc, in.op, in.unknown ? "-" : dmb::mnemonic(in.op).c_str());
                for (uint32_t x : in.operands) std::printf(" %x", x);
                std::printf("\n");
                std::string mn = in.unknown ? "" : dmb::mnemonic(in.op);
                if (mn.rfind("MEMBERCALL", 0) == 0 && in.operands.size() >= 3 &&
                    (in.operands[in.operands.size() - 3] == 0xffdf ||
                     in.operands[in.operands.size() - 3] == 0xffe0)) {  // a global proc index
                    uint32_t gid = in.operands[in.operands.size() - 2];
                    auto r = d->procByGlobalIndex(int(gid));
                    std::printf("   gid %u -> %s | %s\n", gid, r ? r->first.c_str() : "-", r ? r->second.c_str() : "-");
                }
            }
        };
        for (const std::string& want : dis) {
            if (!want.empty() && want[0] == '@') {
                int ord = -1;
                for (size_t t = 0; t < d->types.size(); ++t)
                    if (d->typePath(d->types[t]) == want.substr(1)) ord = int(t);
                int off = 0, wc = 0;
                if (ord >= 0 && d->initThunk(ord, &off, &wc)) {
                    dmb::Proc tp;
                    tp.bcOff = size_t(off);
                    tp.bcLen = size_t(wc) * size_t(d->wide ? 4 : 2);
                    tp.wordBytes = d->wide ? 4 : 2;
                    show(tp, ("THUNK " + want.substr(1)).c_str());
                } else {
                    std::printf("no init thunk for %s\n", want.c_str());
                }
                continue;
            }
            for (size_t i = 0; i < d->procs.size(); ++i)
                if (d->procs[i].path == want) show(d->procs[i], ("PROC " + std::to_string(i) + " " + want).c_str());
        }
        return 0;
    }
    if (vars) std::printf("lists=%zu\n", d->listOffsets.size());
    if (vars) {  // each type's var-init entries as the loader delivers them
        for (size_t t = 0; t < d->types.size(); ++t) {
            auto in = d->typeVarInits(static_cast<int>(t));
            auto co = d->typeConstOverrides(static_cast<int>(t));
            auto dc = d->typeVarDecls(static_cast<int>(t));
            std::printf("%s [var=%u const=%u] inits=%zu consts=%zu decls=%zu:", d->typePath(d->types[t]).c_str(),
                        d->types[t].varInit, d->types[t].constInit, in.size(), co.size(), dc.size());
            for (auto* v : in) std::printf(" %s", v->name.c_str());
            for (auto& v : co) std::printf(" =%s(k%d)", v.name.c_str(), int(v.kind));
            std::printf("\n");
        }
        return 0;
    }
    Heap heap;
    vm::Program prog(heap, *d);
#ifdef WITHIN_HAVE_SQLITE
    auto sqlEngine = sqlitedb::makeEngine();
#endif
#ifdef WITHIN_HAVE_NETCLIENT
    auto netEngine = netclient::makeEngine();
#endif
    phases.afterProgram = vm::mallocInUse();
    vm::Interp in(prog);
    in.security = security;
#ifdef WITHIN_HAVE_NETCLIENT
    in.net = netEngine.get();
#endif
#ifdef WITHIN_PROCCOUNT
    {
        extern std::vector<unsigned long long> gProcInstrs, gProcCalls;
        gProcInstrs.assign(prog.procs.size(), 0);
        gProcCalls.assign(prog.procs.size(), 0);
    }
#endif
#ifdef WITHIN_HAVE_SQLITE
    in.sql = sqlEngine.get();
#endif
    gInterp = &in;
    vm::memCapStart(memLimit, [] { return gInterp; });
    installCrashHandler();
    setvbuf(stdout, nullptr, _IOLBF, 0);  // a crash must not eat the last lines of the log
    uint64_t lines = 0;
    std::vector<uint64_t> hits(counts.size(), 0);
    in.logSink = [&](std::string_view s) {
        ++lines;
        for (size_t k = 0; k < counts.size(); ++k)
            if (s.find(counts[k]) != std::string_view::npos) ++hits[k];
        std::fwrite(s.data(), 1, s.size(), stdout);
        std::fputc('\n', stdout);
    };
    in.pendingLogins = logins;
    in.afterWorldInit = [&] { phases.afterWorld = vm::mallocInUse(); };
    auto t0 = std::chrono::steady_clock::now();
    auto elapsed = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
    double nextRss = rssEvery;
    long peakKb = 0;
    bool timedOut = false;
    if (seconds > 0 || rssEvery > 0 || memLimit > 0 || stopWorldTime > 0)
        in.stopRequested = [&] {
            vm::memCapCheck(in);
            double e = elapsed();
            peakKb = std::max(peakKb, rssKb());
            if (rssEvery > 0 && e >= nextRss) {
                nextRss += rssEvery;
                std::fprintf(stderr,
                             "[%.0fs] rss=%ld MB instrs=%llu calls=%llu faults=%llu defects=%llu lines=%llu "
                             "world.time=%.1f icons=%zu derived=%zu files=%zu\n",
                             e, rssKb() / 1024, (unsigned long long)in.stats.instrs, (unsigned long long)in.stats.calls,
                             (unsigned long long)in.stats.faults, (unsigned long long)in.stats.defects,
                             (unsigned long long)lines, in.worldTime(), in.iconData.size(), in.iconCache.size(),
                             in.iconFiles.size());
            }
            if (seconds > 0 && e >= seconds) {
                timedOut = true;
                return true;
            }
            if (stopWorldTime > 0 && in.worldTime() >= stopWorldTime) {
                timedOut = true;
                return true;
            }
            return false;
        };
    // The budget is checked between scheduler steps; a proc that never yields would outlive it. This aborts the
    // main thread, which prints the running DM proc, its instruction and the native frames.
    pthread_t mainThread = pthread_self();
    if (seconds > 0)
        std::thread([mainThread, seconds] {
            std::this_thread::sleep_for(std::chrono::duration<double>(seconds + 20));
            pthread_kill(mainThread, SIGABRT);
        }).detach();
    if (profilePath) startSampler(profilePath);
    in.boot(ticks);
    writeSampler();
    double sec = elapsed();
    std::fflush(stdout);
    peakKb = std::max(peakKb, rssKb());
    if (stats) ss13::probeSubsystems(in);
    if (tasksAtEnd) std::fprintf(stderr, "%s", in.liveStacks().c_str());
    if (!logins.empty()) ss13::probeClients(in, declareReady);
    if (stats) in.memoryReport(stderr, phases);
    if (stats) {
        std::fprintf(stderr, "end: %s after %.1fs, peak rss %ld MB, %llu log lines, world.time=%.1f\n",
                     timedOut                              ? "STILL RUNNING at the budget"
                     : in.ending() == vm::Ending::Shutdown ? "world deleted"
                     : in.ending() == vm::Ending::Reboot   ? "world rebooted"
                     : in.bootHitTickCap                   ? "STILL RUNNING at the -ticks cap"
                                                           : "returned",
                     sec, peakKb / 1024, (unsigned long long)lines, in.worldTime());
        for (size_t k = 0; k < counts.size(); ++k)
            std::fprintf(stderr, "count[%s] = %llu\n", counts[k].c_str(), (unsigned long long)hits[k]);
    }
    if (in.opqVerify) std::fprintf(stderr, "sight cache mismatches: %llu\n", (unsigned long long)in.opqMismatches);
    for (const auto& m : in.defects) std::fprintf(stderr, "vm defect: %s\n", m.c_str());
    if (stats || tickStats) {
        std::vector<float> t = in.tickWallMs;
        std::sort(t.begin(), t.end());
        auto q = [&](double p) {
            return t.empty() ? 0.0 : double(t[std::min(t.size() - 1, size_t(p * double(t.size())))]);
        };
        size_t over = 0;
        for (float x : t) over += x > float(in.tickLagMs());
        std::fprintf(stderr,
                     "ticks: n=%zu boot=%.1fms p50=%.2fms p95=%.2fms p99=%.2fms max=%.1fms over_lag(%dms)=%zu\n",
                     t.size(), in.bootTickMs, q(0.5), q(0.95), q(0.99), t.empty() ? 0.0 : double(t.back()),
                     in.tickLagMs(), over);
    }
    if (stats)
        std::fprintf(stderr, "del sweeps: %llu (%llu walked the tables), %.2f s\n",
                     (unsigned long long)in.heap.sweeps(), (unsigned long long)in.heap.tableWalks(),
                     in.heap.sweepSeconds());
#ifdef WITHIN_PROCCOUNT
    if (const char* pf = devEnv("WITHIN_PROCCOUNT_FILE")) {
        extern std::vector<unsigned long long> gProcInstrs, gProcCalls;
        if (FILE* fp = std::fopen(pf, "w")) {
            for (size_t i = 0; i < in.prog.procs.size() && i < gProcInstrs.size(); ++i)
                if (gProcInstrs[i] || gProcCalls[i])
                    std::fprintf(fp, "%llu\t%llu\t%s\n", gProcInstrs[i], gProcCalls[i], in.prog.procs[i]->path.c_str());
            std::fclose(fp);
        }
    }
#endif
    if (devEnv("WITHIN_FAULT_HIST")) std::fprintf(stderr, "=== fault histogram ===\n%s", in.faultHistText().c_str());
    if (stats)
        std::fprintf(stderr, "instrs=%llu calls=%llu faults=%llu defects=%llu sleeps=%llu seconds=%.4f cpu=%.2f\n",
                     (unsigned long long)in.stats.instrs, (unsigned long long)in.stats.calls,
                     (unsigned long long)in.stats.faults, (unsigned long long)in.stats.defects,
                     (unsigned long long)in.stats.sleeps, sec, cpuSeconds());
    return 0;
}
