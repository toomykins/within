#include "interp.h"
#include "host.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <new>
#include <stdexcept>
#include <thread>

#include "core/devenv.h"
#include "guard.h"
#include "memcap.h"
#include "opcodes.h"
#include "ops.h"
#include "text.h"

#ifdef WITHIN_PROCCOUNT
// Measurement build (-DWITHIN_PROCCOUNT): per-proc self instructions and returns, indexed by ProcInfo::gid;
// within_vmrun writes them to $WITHIN_PROCCOUNT_FILE at exit.
std::vector<unsigned long long> gProcInstrs, gProcCalls;
#define PC_INS() (f->proc && f->proc->gid < gProcInstrs.size() ? (void)++gProcInstrs[f->proc->gid] : (void)0)
#define PC_CALL() (f->proc && f->proc->gid < gProcCalls.size() ? (void)++gProcCalls[f->proc->gid] : (void)0)
#else
#define PC_INS() ((void)0)
#define PC_CALL() ((void)0)
#endif

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic ignored "-Wpedantic"  // computed goto: labels as values
#ifdef __clang__
#pragma clang diagnostic ignored "-Wgnu-label-as-value"
#endif
#define WITHIN_COMPUTED_GOTO 1
#else
#define WITHIN_COMPUTED_GOTO 0
#endif

namespace within::vm {

namespace {

constexpr size_t kOpSpace = 0x200;
struct Entry {
    OpFn fn = nullptr;
    const char* name = nullptr;
};
Entry g_ops[kOpSpace];
size_t g_count = 0;

constexpr uint32_t kInlineStack = 12;
constexpr uint32_t kProcFlagBackground = 0x100;  // the proc descriptor's `set background = 1` bit

std::string vformat(const char* fmt, va_list ap) {
    va_list ap2;
    va_copy(ap2, ap);
    int n = std::vsnprintf(nullptr, 0, fmt, ap2);
    va_end(ap2);
    std::string s(static_cast<size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) std::vsnprintf(s.data(), s.size() + 1, fmt, ap);
    return s;
}

}  // namespace

void Interp::registerOp(uint16_t op, OpFn fn, const char* name) {
    if (op >= kOpSpace) throw std::logic_error("vm: registerOp opcode out of range");
    if (g_ops[op].fn) throw std::logic_error(std::string("vm: registerOp double registration for ") + name);
    g_ops[op] = {fn, name};
    ++g_count;
}
OpFn Interp::swapOp(uint16_t op, OpFn fn) {
    initRegistry();
    OpFn old = g_ops[op].fn;
    g_ops[op].fn = fn;
    return old;
}

bool Interp::dispatched(uint16_t op) { return op < kOpSpace && g_ops[op].fn != nullptr; }
size_t Interp::dispatchedCount() { return g_count; }
const char* Interp::opName(uint16_t op) { return op < kOpSpace && g_ops[op].name ? g_ops[op].name : ""; }

void Frame::growStack() {
    uint32_t ncap = cap * 2;
    auto* ns = static_cast<Value*>(std::malloc(ncap * sizeof(Value)));
    if (!ns) throw std::bad_alloc();
    std::memcpy(static_cast<void*>(ns), static_cast<void*>(stack), hw * sizeof(Value));
    std::memset(static_cast<void*>(ns + hw), 0, (ncap - hw) * sizeof(Value));
    if (stackOwned) std::free(stack);
    stack = ns;
    stackOwned = true;
    cap = ncap;
}

void Interp::initRegistry() {
    static std::once_flag once;
    std::call_once(once, [] {
        registerCoreOps();
        registerFlowOps();
        registerCallOps();
        registerTextOps();
        registerListOps();
        registerMathOps();
        registerAtomOps();
        registerMoveOps();
        registerFileOps();
        registerJsonOps();
        registerStdOps();
        registerGradientOps();
        registerBuiltinOps();
        registerUiOps();
    });
}

Interp::Interp(Program& p) : prog(p), heap(p.heap) {
    initRegistry();
    const char* lc = devEnv("WITHIN_LOOP_CHECKS");
    loopChecks_ = !(lc && std::strcmp(lc, "0") == 0);
    tickStartNs_ = wallNs();
    const char* tc = devEnv("WITHIN_TICK_CLOCK");
    virtualTickClock = tc && std::strcmp(tc, "virtual") == 0;
    const char* sn = devEnv("WITHIN_SPAWN_NOW");
    spawnNowOn = !(sn && std::strcmp(sn, "0") == 0);
    const char* wf = devEnv("WITHIN_WORLD_NEW_FIRST");
    worldNewFirst = !(wf && std::strcmp(wf, "0") == 0);
    const auto& w = p.dmb.world;
    if (w.fps > 0) tickLagMs_ = std::max(1, 1000 / w.fps);
    heap.hooks.ctx = this;
    heap.hooks.datumZero = [](void* c, Datum* d) { static_cast<Interp*>(c)->datumZero(d); };
    heap.hooks.datumDestroying = [](void* c, Datum* d) { static_cast<Interp*>(c)->datumDestroying(d); };
    heap.hooks.listTouched = [](void* c, const List* l) {
        auto* in = static_cast<Interp*>(c);
        if (l->hooked()) {
            if (!in->opqInSetLoc) ++Datum::watchEpoch;
            return;
        }
        in->visTouched(l);
    };
    heap.hooks.atomVarTouched = [](void* c, Datum* d) {
        auto* in = static_cast<Interp*>(c);
        auto* a = static_cast<Atom*>(d);
        in->forgetTile(a->tag() == Tag::Turf ? a : a->loc);
    };
    heap.hooks.frozenGone = [](void* c, Datum* d) { static_cast<Interp*>(c)->lookGone(d); };
    heap.hooks.listFreed = [](void* c, const List* l) { static_cast<Interp*>(c)->visFreed(l); };
    faultHistOn_ = devEnv("WITHIN_FAULT_HIST") != nullptr;
    {
        const char* ef = devEnv("WITHIN_ECHO_FILE_WRITES");
        echoFileWrites_ = ef && std::strcmp(ef, "1") == 0;
    }
    if (const char* sv = devEnv("WITHIN_SIGHT_VERIFY")) opqVerify = std::strcmp(sv, "1") == 0;
    Datum::watchSlot = 0xffff;  // this world's atom opacity slot is found at the first sight test
    Datum::lightSlot = 0xffff;
    ++Datum::watchEpoch;
    heap.hooks.visitRoots = [](void* c, SlotFn fn, void* fc) {
        auto* in = static_cast<Interp*>(c);
        for (Value& g : in->globals) fn(fc, g);
        fn(fc, in->worldDatum_);
        for (auto& t : in->tasks_) {
            for (Frame* fr = t->top; fr; fr = fr->caller) {
                Value* s = fr->slots();
                for (uint32_t i = 0; i < fr->nslots; ++i) fn(fc, s[i]);
                for (uint32_t i = 0; i < fr->hw; ++i) fn(fc, fr->stack[i]);
                fn(fc, fr->dot);
            }
        }
    };
    seedRandom(1);  // the same numbers in every run unless the host seeds it
}

Interp::~Interp() {
    saveSync(*this);
    for (const auto& [key, v] : savedFiles)
        if (isFileValue(v)) std::remove(filePath(v).c_str());
    if (!savedDir.empty()) std::remove(savedDir.c_str());
    heap.hooks.datumZero = nullptr;
    heap.hooks.datumDestroying = nullptr;
    heap.hooks.listTouched = nullptr;
    heap.hooks.atomVarTouched = nullptr;
    heap.hooks.listFreed = nullptr;
    heap.hooks.frozenGone = nullptr;
    heap.hooks.visitRoots = nullptr;
    for (auto& t : tasks_) {
        if (t->netWait && t->netId && net) net->cancel(t->netId);
        while (t->top) {
            Frame* c = t->top->caller;
            freeFrame(t->top);
            t->top = c;
        }
    }
    globals.clear();
    areaViews_.clear();
    worldParams_ = Value();
    for (auto& bucket : framePool_)
        for (Frame* f : bucket) std::free(f);
}

// ---------------------------------------------------------------------------------------------------
// Frames
// ---------------------------------------------------------------------------------------------------

Frame* Interp::newFrame(ProcInfo* p, uint32_t nslots) {
    size_t hdr = (sizeof(Frame) + 7) / 8;
    size_t words = hdr + nslots + kInlineStack;
    void* mem = nullptr;
    if (words < framePool_.size() + 0 && !framePool_[words].empty()) {
        mem = framePool_[words].back();
        framePool_[words].pop_back();
    } else {
        mem = std::malloc(words * 8);
        if (!mem) throw std::bad_alloc();
    }
    auto* f = new (mem) Frame();
    f->proc = p;
    f->nslots = nslots;
    f->blockWords = static_cast<uint32_t>(words);
    Value* s = f->slots();
    std::memset(static_cast<void*>(s), 0, (nslots + kInlineStack) * 8);
    f->stack = s + nslots;
    f->cap = kInlineStack;
    return f;
}

void Interp::unwindFrame(Frame* f) {
    while (f->sp) f->pop();  // leftovers of a frame killed by a fault
    if (f->nslots) {
        std::vector<uint64_t> bits(f->nslots);
        Value* s = f->slots();
        for (uint32_t i = 0; i < f->nslots; ++i) bits[i] = s[i].releaseBits();
        heap.releaseBackToFront(bits.data(), bits.size());
    }
    f->cached = Value();
    for (uint32_t i = f->hw; i-- > 0;) f->stack[i] = Value();  // stale operand slots go after the receiver register
    f->argsList = Value();
    f->elemIdx = Value();
    f->retOverride = Value();
    f->dot = Value();
    f->src = Value();
    f->usr = Value();
}

void Interp::freeFrame(Frame* f) {
    if (f->serial || !f->argsList.isNull()) [[unlikely]]
        frameGone(f);
    unwindFrame(f);
    if (f->stackOwned) std::free(f->stack);
    delete f->enums;
    delete f->enumSaves;
    delete f->regSaves;
    delete f->scopes;
    uint32_t words = f->blockWords;
    f->~Frame();
    if (words >= framePool_.size()) framePool_.resize(words + 1);
    if (framePool_[words].size() < 256)
        framePool_[words].push_back(f);
    else
        std::free(f);
}

Frame* Interp::enter(Frame* caller, ProcInfo* p, const Value& src, Value* args, uint32_t argc) {
    const Code& c = prog.code(*p);
    uint32_t nargs = std::max(p->nargs, argc);
    uint32_t nloc = p->nlocals;
    Frame* f = newFrame(p, nloc + nargs);
    f->code = &c;
    f->caller = caller;
    f->argc = argc;
    f->depth = caller ? caller->depth + 1 : nestBase_ + 1;
    f->src = src;
    Value* s = f->slots();
    for (uint32_t i = 0; i < argc; ++i) s[nloc + i] = std::move(args[i]);
    return f;
}

// ---------------------------------------------------------------------------------------------------
// Tasks and the scheduler
// ---------------------------------------------------------------------------------------------------

// Tells what every frame of a task runs on that a queued task does.
void Interp::parkSrcs(Task* t) {
    for (Frame* fr = t->top; fr; fr = fr->caller)
        if (fr->src.isHeap() && !fr->src.isString() && !fr->src.isList()) fr->src.datum()->park();
}

void Interp::killProcsOf(const Datum* d) {
    walkForget(d);
    if (!d->parked() || d->rc <= 1) return;  // teardown's own reference: no frame has it as src
    uint64_t bits = Value::adopt(const_cast<Datum*>(d)).releaseBits();
    auto holdsSrc = [&](Task* t) {
        for (Frame* fr = t->top; fr; fr = fr->caller)
            if (fr->src.bits() == bits) return true;
        return false;
    };
    std::vector<Task*> victims;
    for (auto it = sleeping_.begin(); it != sleeping_.end();) {
        auto& v = it->second;
        for (size_t k = 0; k < v.size();) {
            if (v[k] != curTask && holdsSrc(v[k])) {
                victims.push_back(v[k]);
                v.erase(v.begin() + static_cast<std::ptrdiff_t>(k));
            } else {
                ++k;
            }
        }
        it = v.empty() ? sleeping_.erase(it) : std::next(it);
    }
    for (auto* q : {&ready_})
        for (auto it = q->begin(); it != q->end();) {
            if (*it != curTask && holdsSrc(*it)) {
                victims.push_back(*it);
                it = q->erase(it);
            } else {
                ++it;
            }
        }
    for (Task* t : victims) {
        Frame* top = t->top;
        t->top = nullptr;
        t->finished = true;
        while (top) {
            Frame* c = top->caller;
            freeFrame(top);
            top = c;
        }
        freeTasks_.push_back(t);
    }
}

Task* Interp::newTask(Frame* top) {
    Task* t;
    if (!freeTasks_.empty()) {
        t = freeTasks_.back();
        freeTasks_.pop_back();
        *t = Task();
    } else {
        tasks_.push_back(std::make_unique<Task>());
        t = tasks_.back().get();
    }
    t->top = top;
    t->seq = ++seq_;
    return t;
}

int64_t Interp::ticksForDelay(double ds) const {
    if (!(ds > 0)) return 0;
    float perTick = 100.0f / float(tickLagMs_);
    double t = std::max(1.0, std::floor(double(float(ds) * perTick)));
    return static_cast<int64_t>(std::min(t, 1e15));  // sleep(world.tick_usage) before the first tick is ~1e13
}

void Interp::sleepTask(Task* t, int64_t ticks) {
    parkSrcs(t);
    ++stats.sleeps;
    if (ticks <= 0) {
        ready_.push_back(t);
    } else {
        t->wake = ticks_ + ticks;
        sleeping_[t->wake].push_back(t);
    }
}

void Interp::spawnAfter(Task* t, int64_t ticks) {
    parkSrcs(t);
    if (ticks <= 0) {
        ready_.push_back(t);
    } else {
        t->wake = ticks_ + ticks;
        sleeping_[t->wake].push_back(t);
    }
}

void Interp::queueWorldNew(Task* t) {
    worldNewTask_ = t;
    parkSrcs(t);
    if (worldNewFirst)
        ready_.push_front(t);
    else
        ready_.push_back(t);
}

void Interp::spawnNow(Task* t, Frame& caller) {
    Frame* body = t->top;
    body->depth = caller.depth + 1;
    body->traceParent = &caller;  // a fault in the body lists the caller's stack under it
    uint32_t outer = nestBase_;
    nestBase_ = caller.depth;
    Task* saved = curTask;
    ownStack_ = true;
    RunResult r = run(t);
    nestBase_ = outer;
    curTask = saved;
    if (r == RunResult::Finished) {
        if (t->hooked) runFinishHook(t);
        freeTasks_.push_back(t);
        return;
    }
    // Asleep it lives on in the scheduler on its own: its stack no longer runs above the caller's.
    t->detached = true;
    if (uint32_t shift = body->depth - 1)
        for (Frame* fr = t->top; fr; fr = fr->caller) fr->depth -= shift;
    body->traceParent = nullptr;
}

void Interp::advance(int64_t n) {
    if (n < 1) n = 1;
    saveSync(*this);
    cpuRing_[cpuAt_++ % kCpuWindow] = bootTick_ ? 0.0 : tickUsage();
    double wallMs = double(wallNs() - tickStartNs_) / 1e6;
    if (bootTick_)
        bootTickMs = wallMs;
    else if (tickWallMs.size() < (1u << 20))
        tickWallMs.push_back(float(wallMs));
    beginTick();
    pollNet();
    ticks_ += n;
    timeMs_ += n * tickLagMs_;
    if (!tick5Seen_ && timeMs_ >= 500) {
        tick5Seen_ = true;
        Value hold = heap.str("\x01tick5");
        hold.releaseBits();
    }
    icon::Cell::packHot();  // the icon cells this tick's procs unpacked
    if (ticks_ >= nextCompactTick_) {
        Heap::CompactStats st = heap.compactLists();
        runCompact.pending += st.pending;
        runCompact.trimmedBytes += st.trimmedBytes;
        nextCompactTick_ = ticks_ * 4;
        // What start-up read of the mapped files is not read again; vis_locs rebuilds its index when next asked.
        prog.dmb.dropResident();
        if (prog.rsc) prog.rsc->dropResident();
        std::unordered_map<const Datum*, std::vector<const List*>>().swap(visIndex_);

        visStale_ = true;
    }
    while (!sleeping_.empty() && sleeping_.begin()->first <= ticks_) {
        auto& v = sleeping_.begin()->second;
        for (int pass = 0; pass < 2; ++pass)
            for (Task* t : v)
                if (t->movement == (pass == 0)) ready_.push_back(t);
        sleeping_.erase(sleeping_.begin());
    }
}

bool Interp::overCap(const char* site) {
    if (taskCap == 0 || pending() < taskCap) return false;
    if (taskCapHits++ == 0)
        logLine(std::string("vm: scheduler task cap (") + std::to_string(taskCap) + ") reached at " + site +
                ": dropping further spawn()/set waitfor=0 calls until the backlog drains");
    return true;
}

bool Interp::schedulerIdle() const { return ready_.empty() && sleeping_.empty() && netWaiters_.empty(); }

void Interp::pollNet() {
    if (netWaiters_.empty() || !net) return;
    size_t keep = 0;
    for (Task* t : netWaiters_) {
        auto r = std::make_shared<NetReply>();
        if (net->poll(t->netId, *r)) {
            t->netReply = std::move(r);
            parkSrcs(t);
            ready_.push_back(t);
        } else {
            netWaiters_[keep++] = t;
        }
    }
    netWaiters_.resize(keep);
}

size_t Interp::pending() const {
    size_t n = ready_.size() + netWaiters_.size();
    for (const auto& kv : sleeping_) n += kv.second.size();
    return n;
}

void Interp::boot(int64_t maxTicks) {
    ProcInfo* wn = prog.worldNew();
    if (!wn) return;
    initWorld();
    if (afterWorldInit) afterWorldInit();
    std::vector<Value> none;
    Frame* f = enter(nullptr, wn, world(), nullptr, 0);
    Task* t = newTask(f);
    queueWorldNew(t);
    int64_t startTick = ticks_;
    uint32_t spin = 0;
    for (;;) {
        if (ended()) break;
        if (stopRequested && (++spin & 255) == 0 && stopRequested()) break;
        if (!pendingLogins.empty() && (t->finished || ticks_ >= startTick + 50)) {
            std::vector<std::string> keys;
            keys.swap(pendingLogins);
            for (const std::string& k : keys) connectClient(k);
        }
        if (ready_.empty() && !netWaiters_.empty()) {
            pollNet();
            if (ready_.empty()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            continue;
        }
        if (ready_.empty()) {
            if (sleeping_.empty()) break;
            int64_t next = sleeping_.begin()->first;
            if (next - startTick > maxTicks) {
                bootHitTickCap = true;
                break;
            }
            idleSkippedMs_ += (next - ticks_) * tickLagMs_;
            advance(next - ticks_);
            continue;
        }
        runNext();
    }
    if (ending_ == Ending::Shutdown) runWorldDel();
}

void Interp::runNext() {
    Task* n = ready_.front();
    ready_.pop_front();
    fromQueue_ = n != worldNewTask_;
    if (!fromQueue_) worldNewTask_ = nullptr;
    run(n);
    // Until it returns or sleeps, /world/New sees what the world was compiled with.
    if (!fromQueue_ && startHidden) storeWorldVar(heap.strings().pinEngine("visibility"), Value::number(0));
    if (n == bootTask && n->finished) bootDone = true;
    if (n->finished) {
        if (n->hooked) runFinishHook(n);
        freeTasks_.push_back(n);
    }
    fromQueue_ = false;
}

void Interp::end(Ending e) {
    if (ending_ == Ending::Reboot || (e == Ending::Shutdown && (rebooting_ || ending_ != Ending::None))) return;
    ending_ = e;
    endNow_ = !fromQueue_ && ready_.empty();
}

ProcInfo* Interp::worldProc(const char* name) {
    const DmString* n = heap.strings().find(name);
    int wt = prog.typeByPath("/world");
    ProcInfo* p = n && wt >= 0 ? prog.findProc(wt, n) : nullptr;
    return p && p->d ? p : nullptr;
}

void Interp::runWorldDel() {
    if (worldDelRun_) return;
    worldDelRun_ = true;
    if (ProcInfo* p = worldProc("Del")) callFromNative(p, world(), {});
}

void Interp::rebootDefault() {
    rebooting_ = true;
    lastSlept = nullptr;
    runWorldDel();
    if (lastSlept) {
        delAsleep_ = true;
        onFinish(lastSlept, [this](Value) {
            delAsleep_ = false;
            end(Ending::Reboot);
        });
    } else if (!delAsleep_) {
        end(Ending::Reboot);
    }
    lastSlept = nullptr;
    throw RebootUnwind{};
}

void Interp::reboot(Value reason) {
    if (ProcInfo* p = worldProc("Reboot")) {
        callFromNative(p, world(), {std::move(reason)});
        return;
    }
    try {
        rebootDefault();
    } catch (const RebootUnwind&) {}
}

Value Interp::callFromNative(ProcInfo* p, Value src, std::vector<Value> args, Value usr) {
    bool wantDot = wantSleptDot;
    wantSleptDot = false;
    uint32_t outer = nestBase_;
    nestBase_ = curTask && curTask->top ? curTask->top->depth : 0;
    Frame* f = enter(nullptr, p, Value(), args.data(), static_cast<uint32_t>(args.size()));
    f->src = std::move(src);
    f->usr = std::move(usr);
    f->traceParent = curTask ? curTask->top : nullptr;
    nestBase_ = outer;
    if (f->depth >= static_cast<uint32_t>(maxDepth)) {  // a Del() chain nested past the limit
        reportFault(f, kRecursionMsg);
        ++stats.faults;
        freeFrame(f);
        return Value();
    }
    Task* t = newTask(f);
    Task* saved = curTask;
    lastSlept = nullptr;
    nestBase_ = f->depth - 1;
    if (stat.claim) {
        stat.claim = false;
        stat.owner = t;
    }
    RunResult r;
    try {
        r = run(t);
    } catch (const RebootUnwind&) {
        nestBase_ = outer;
        curTask = saved;
        freeTasks_.push_back(t);
        throw;
    }
    nestBase_ = outer;
    curTask = saved;
    if (r == RunResult::Finished) {
        Value out = std::move(t->result);
        freeTasks_.push_back(t);
        return out;
    }
    t->detached = true;  // slept: it lives on in the scheduler, native code gets null
    lastSlept = t;
    // Woken later it runs on its own, so its depth counts its own frames only, not the caller it was started under.
    if (uint32_t shift = f->depth - 1)
        for (Frame* fr = t->top; fr; fr = fr->caller) fr->depth -= shift;
    if (wantDot) sleptDot = f->dot;
    f->traceParent = nullptr;
    return Value();
}

void Interp::onFinish(Task* t, std::function<void(Value)> fn) {
    t->hooked = true;
    finishHooks_[t] = std::move(fn);
}

void Interp::runFinishHook(Task* t) {
    auto it = finishHooks_.find(t);
    if (it == finishHooks_.end()) return;
    auto fn = std::move(it->second);
    finishHooks_.erase(it);
    t->hooked = false;
    fn(std::move(t->result));
}

// ---------------------------------------------------------------------------------------------------
// Faults
// ---------------------------------------------------------------------------------------------------

Status Interp::raiseNative(Frame& f, const Value& recv, const char* member, const std::vector<Value>& args,
                           const std::vector<Value>& defaults, const char* msg, const std::vector<Value>* viaNew) {
    faultMsg = msg;
    faultFrame = &f;
    std::string a;
    size_t n = std::max(args.size(), defaults.size());
    for (size_t i = 0; i < n; ++i) {
        if (i) a += ", ";
        a += argText(i < args.size() && !args[i].isNull() ? args[i] : (i < defaults.size() ? defaults[i] : Value()));
    }
    nativeFault.on = true;
    nativeFault.top = &f;
    nativeFault.name = member;
    nativeFault.path = typePath(recv) + (std::string_view(member) == "New" ? "/" : "/proc/") + member;
    nativeFault.srcText = atomText(recv);
    nativeFault.line = atomText(recv) + ": " + member + "(" + a + ")";
    if (viaNew) {
        std::string na;
        for (size_t i = 0; i < viaNew->size(); ++i) na += (i ? ", " : "") + argText((*viaNew)[i]);
        nativeFault.line += "\n" + atomText(recv) + ": New(" + na + ")";
    }
    nativeFault.usrSrc = recv;
    if (curTask && findCatchFrame(curTask)) return Status::Fault;
    // Uncaught, the member's own frame dies and its caller carries on with null.
    ++stats.faults;
    if (faultHistOn_) noteFault(&f, msg, false);
    reportFault(&f, msg);
    faultFrame = nullptr;
    return Status::Ok;
}

Status Interp::raise(Frame& f, const char* fmt, ...) {
    nativeFault.on = false;
    va_list ap;
    va_start(ap, fmt);
    faultMsg = vformat(fmt, ap);
    va_end(ap);
    faultFrame = &f;
    return Status::Fault;
}
Status Interp::raiseText(Frame& f, std::string msg) {
    nativeFault.on = false;
    faultMsg = std::move(msg);
    faultFrame = &f;
    return Status::Fault;
}
bool Interp::appendFileLine(const std::string& path, std::string_view text) {
    std::string p = path;
    for (char& c : p)
        if (c == '\\') c = '/';
    std::error_code ec;
    std::filesystem::path fp(p);
    if (fp.has_parent_path()) std::filesystem::create_directories(fp.parent_path(), ec);
    std::ofstream out(p, std::ios::binary | std::ios::app);
    if (!out) return false;
    out.write(text.data(), std::streamsize(text.size()));
    out.put('\n');
    return bool(out);
}
Status Interp::checkDisk(Frame& f, const std::string& path) {
    saveSync(*this);  // what the file procs see is what the savefiles hold
    if (security == SecurityLevel::Trusted || given_.count(path)) return Status::Ok;
    std::string v = diskViolation(security, path);
    return v.empty() ? Status::Ok : raiseText(f, std::move(v));
}
Status Interp::checkFiles(Frame& f, const Value& v) {
    if (security == SecurityLevel::Trusted) return Status::Ok;
    if (isFileValue(v)) return checkDisk(f, filePath(v));
    if (!v.isList()) return Status::Ok;
    const List* l = v.list();
    for (const Value& e : *l)
        for (const Value& x : {e, l->hasAssoc() ? l->assocGet(e) : Value()})
            if (isFileValue(x))
                if (Status s = checkDisk(f, filePath(x)); s != Status::Ok) return s;
    return Status::Ok;
}
bool Interp::diskRefusedNative(Frame& f, const Value& recv, const char* member, const std::vector<Value>& args,
                               const std::vector<Value>& defaults, const std::string& path, Status& st,
                               const std::vector<Value>* viaNew) {
    if (security == SecurityLevel::Trusted || given_.count(path)) return false;
    std::string v = diskViolation(security, path);
    if (v.empty()) return false;
    st = raiseNative(f, recv, member, args, defaults, v.c_str(), viaNew);
    return true;
}
Status Interp::checkShell(Frame& f) {
    return security == SecurityLevel::Trusted ? Status::Ok : raiseText(f, kShellViolation);
}
Status Interp::checkCallExt(Frame& f) {
    return security == SecurityLevel::Trusted ? Status::Ok : raiseText(f, kCallExtViolation);
}
Status Interp::defect(Frame& f, const char* fmt, ...) {
    nativeFault.on = false;
    va_list ap;
    va_start(ap, fmt);
    faultMsg = vformat(fmt, ap);
    va_end(ap);
    faultFrame = &f;
    return Status::Defect;
}

// A value as a trace line names it: an atom with its article and path.
std::string Interp::atomText(const Value& v) {
    if (v.isNull()) return "null";
    if (v.tag() == Tag::World) return dmOperand(v);
    if (!v.isHeap() || !isAtomType(typeOf(v))) return toText(v) + " (" + typePath(v) + ")";
    return dmOperand(v);
}

// An argument in a trace line: text is quoted, null is spelled out and an object carries its path.
std::string Interp::argText(const Value& v) {
    if (v.isNull()) return "null";
    if (v.tag() == Tag::World) return dmOperand(v);
    if (static_cast<uint8_t>(v.tag()) == Program::kResourceTag && prog.resourceOf(v)) return dmOperand(v);
    if (v.isString()) return "\"" + std::string(v.str()->view()) + "\"";
    if (v.isList()) return "/list (/list)";
    if (v.isHeap() && v.tag() != Tag::World) {
        std::string p = typePath(v);
        if (p == "/image" || p.rfind("/image/", 0) == 0) return "";
        if (isAtomType(typeOf(v))) return atomText(v);
        const std::string t = toText(v);
        return t + (t.empty() ? "" : " ") + "(" + p + ")";
    }
    if (v.tag() == Tag::DatumType) return typePath(v) + " (" + typePath(v) + ")";
    return toText(v);
}

std::string Interp::frameLine(const Frame* fr) {
    std::string name(fr->proc->name ? fr->proc->name->view() : std::string_view());
    if (name.empty()) {
        size_t i = fr->proc->path.rfind('/');
        if (i != std::string::npos) name = fr->proc->path.substr(i + 1);
        std::replace(name.begin(), name.end(), '_', ' ');
    }
    std::string prefix;
    if (!fr->src.isNull() && fr->src.tag() == Tag::World)
        prefix = "world: ";
    else if (!fr->src.isNull())
        prefix = atomText(fr->src) + ": ";
    std::string args;
    Value* s = const_cast<Frame*>(fr)->slots();
    for (uint32_t i = 0; i < fr->nslots - fr->proc->nlocals; ++i) {
        if (i) args += ", ";
        args += argText(s[fr->proc->nlocals + i]);
    }
    return prefix + name + "(" + args + ")";
}

std::string Interp::traceBlock(Frame* top, const std::string& msg, bool brief) {
    std::string b = "runtime error: " + msg + "\n";
    if (!top) return b;
    const bool native = nativeFault.on && nativeFault.top == top;
    ProcInfo* p = top->proc;
    std::string pname(p->name ? p->name->view() : std::string_view());
    if (native) {
        b += "proc name: " + nativeFault.name + " (" + nativeFault.path + ")\n";
        if (brief) return b;
        b += top->usr.bits() == nativeFault.usrSrc.bits() ? "  usr: (src)\n" : "  usr: " + atomText(top->usr) + "\n";
        b += "  src: " + nativeFault.srcText + "\n";
    } else {
        b += (p->path.find("/verb/") == std::string::npos ? "proc name: " : "verb name: ") + pname + " (" + p->path +
             ")\n";
        const DmString* file = nullptr;
        uint32_t line = 0;
        if (sourceLine(top, file, line))
            b += "  source file: " + std::string(file->view()) + "," + std::to_string(line) + "\n";
        if (brief) return b;
        bool same = top->usr.bits() == top->src.bits();
        b += same ? "  usr: (src)\n" : "  usr: " + atomText(top->usr) + "\n";
        b += "  src: " + atomText(top->src) + "\n";
        // What can move is followed by where it is.
        auto where = [&](const char* label, const Value& v) {
            if (!v.isHeap() || (v.tag() != Tag::Obj && v.tag() != Tag::Mob)) return;
            Atom* loc = static_cast<Atom*>(v.datum())->loc;
            b += label + (loc ? atomText(Value::of(loc)) : std::string("null")) + "\n";
        };
        if (!same) where("  usr.loc: ", top->usr);
        where("  src.loc: ", top->src);
    }
    b += "  call stack:\n";
    std::vector<std::string> lines;
    if (native) lines.push_back(nativeFault.line);
    for (const Frame* fr = top; fr; fr = fr->caller ? fr->caller : fr->traceParent) lines.push_back(frameLine(fr));
    size_t n = lines.size();
    if (n <= 21) {
        for (const std::string& l : lines) b += l + "\n";
    } else {
        for (size_t k = 0; k < 10; ++k) b += lines[k] + "\n";
        b += "...\n";
        std::vector<size_t> tail;
        for (size_t k = (n - 1) | 1; k > 0 && k >= 21 && tail.size() < 9; k -= 2) {
            if (k < n) tail.push_back(k);
            if (k < 2) break;
        }
        for (size_t k = 19; tail.size() < 9 && k >= 10; --k) tail.push_back(k);
        if (std::find(tail.begin(), tail.end(), n - 1) == tail.end()) tail.push_back(n - 1);
        std::sort(tail.begin(), tail.end());
        for (size_t k : tail) b += lines[k] + "\n";
    }
    return b;
}

Frame* Interp::findCatchFrame(Task* t) {
    for (Frame* fr = t->top; fr; fr = fr->caller)
        if (fr->scopes && !fr->scopes->empty()) return fr;
    return nullptr;
}

void Interp::deliverCatch(Task* t, Frame* cf, Value v) {
    while (t->top != cf) {
        Frame* dead = t->top;
        t->top = dead->caller;
        freeFrame(dead);
    }
    Scope s = cf->scopes->back();
    cf->scopes->pop_back();
    while (cf->sp > s.sp) cf->pop();
    while (cf->sp < s.sp) cf->push(Value());
    if (cf->enums && cf->enums->size() > s.enums) cf->enums->resize(s.enums);
    cf->push(std::move(v));
    cf->ip = s.catchIdx;
}

// What a catch block receives for an engine-raised fault: an /exception whose name is the message, whose desc is the
// trace body, and whose file and line are where the proc was.
Value Interp::makeException(Frame* origin, const std::string& msg) {
    std::string blk = traceBlock(origin, msg, shortTrace());
    nativeFault.on = false;
    return exceptionOf(origin, msg, blk);
}

Value Interp::exceptionOf(Frame* origin, const std::string& msg, const std::string& blk) {
    int t = prog.typeByPath("/exception");
    if (t < 0) return str(msg);
    Value e = newDatumOf(t);
    std::string desc = blk.substr(blk.find('\n') == std::string::npos ? blk.size() : blk.find('\n') + 1);
    Frame dummy;
    auto set = [&](const char* n, Value v) {
        if (const DmString* k = heap.strings().find(n)) setField(dummy, e, k, std::move(v));
    };
    set("name", str(msg));
    set("desc", str(desc));
    const DmString* file = nullptr;
    uint32_t line = 0;
    if (sourceLine(origin, file, line)) {
        set("file", str(std::string(file->view())));
        set("line", Value::number(float(line)));
    }
    return e;
}

bool Interp::sourceLine(const Frame* fr, const DmString*& file, uint32_t& line) const {
    file = nullptr;
    line = 0;
    if (!fr || !fr->code) return false;
    const std::vector<Ins>& ins = fr->code->ins;
    for (size_t k = std::min<size_t>(fr->ip, ins.size()); k-- > 0;) {
        if (ins[k].op == OP_DBGLINE && !line) {
            line = ins[k].a;
        } else if (ins[k].op == OP_DBGFILE) {
            file = prog.codeString(ins[k].a);
            break;
        }
    }
    return file && line;
}

bool Interp::wantsWorldError(const Frame* origin) {
    if (inWorldError_) return false;
    if (!worldErrorLooked_) {
        worldErrorLooked_ = true;
        int wt = prog.typeByPath("/world");
        const DmString* n = heap.strings().find("Error");
        ProcInfo* p = wt >= 0 && n ? prog.findProc(wt, n) : nullptr;
        if (p && p->d) worldError_ = p;
    }
    return worldError_ && !(origin && origin->depth + 1 >= static_cast<uint32_t>(maxDepth));
}

void Interp::callWorldError(Frame* origin, Value e, const std::string& blk) {
    inWorldError_ = true;
    pendingErrorBlock_ = blk;
    Frame* savedTop = curTask ? curTask->top : nullptr;
    if (curTask && origin) curTask->top = origin;
    callFromNative(worldError_, world(), {std::move(e)}, origin ? origin->usr : Value());
    if (curTask) curTask->top = savedTop;
    pendingErrorBlock_.clear();
    inWorldError_ = false;
}

void Interp::worldErrorDefault() {
    if (!pendingErrorBlock_.empty()) logBlock(pendingErrorBlock_);
}

void Interp::logBlock(const std::string& blk) {
    size_t start = 0;
    while (start < blk.size()) {
        size_t nl = blk.find('\n', start);
        if (nl == std::string::npos) nl = blk.size();
        logLine(std::string_view(blk).substr(start, nl - start));
        start = nl + 1;
    }
}

// The frame took 2^20 loop jumps since it started or last slept. A proc declared `set background = 1` is never counted,
// and world.loop_checks = 0 (compiled) turns the check off. On unless WITHIN_LOOP_CHECKS=0.
bool Interp::loopYield(Frame& f) {
    if (!loopChecks_) return false;
    if (prog.dmb.loopChecksOff) return false;
    if (f.proc && f.proc->d && (f.proc->d->descFlags & kProcFlagBackground)) return false;
    if (f.flags & FF_BACKGROUND) {
        sleepTask(curTask, 1);
        return true;
    }
    f.flags |= FF_BACKGROUND;
    static constexpr std::string_view kPrefix = "runtime error: ";
    std::string blk = traceBlock(&f, kLoopMsg).substr(kPrefix.size());
    size_t start = 0;
    while (start < blk.size()) {
        size_t nl = blk.find('\n', start);
        if (nl == std::string::npos) nl = blk.size();
        logLine(std::string_view(blk).substr(start, nl - start));
        start = nl + 1;
    }
    sleepTask(curTask, 0);
    return true;
}

void Interp::noteFault(Frame* origin, const std::string& msg, bool caught) {
    std::string k;
    const DmString* file = nullptr;
    uint32_t line = 0;
    if (origin && sourceLine(origin, file, line))
        k = std::string(file->view()) + ":" + std::to_string(line);
    else
        k = "?";
    k += "\t" + (origin && origin->proc ? origin->proc->path : std::string("?")) + "\t" +
         (caught ? "caught" : "logged") + "\t";
    for (char ch : msg) k += (ch >= '0' && ch <= '9') ? '#' : ch;
    k += "\tvia";
    int n = 0;
    for (Frame* c = origin ? origin->caller : nullptr; c && n < 3; c = c->caller, ++n)
        k += " " + c->proc->path + (n == 0 && c->src.isHeap() ? "<" + typePath(c->src) + ">" : "");
    ++faultHist_[k];
}

std::string Interp::faultHistText() const {
    std::vector<std::pair<uint64_t, const std::string*>> v;
    for (auto& e : faultHist_) v.push_back({e.second, &e.first});
    std::sort(v.begin(), v.end(),
              [](auto& a, auto& b) { return a.first != b.first ? a.first > b.first : *a.second < *b.second; });
    std::string out;
    for (auto& e : v) out += std::to_string(e.first) + "\t" + *e.second + "\n";
    return out;
}

void Interp::reportFault(Frame* origin, const std::string& msg) {
    if (faultThrown) {  // an uncaught `throw` logs its first line only; the handler gets the thrown value
        faultThrown = false;
        std::string line = "runtime error: " + msg;
        if (wantsWorldError(origin))
            callWorldError(origin, std::move(faultThrownValue), line);
        else
            logLine(line);
        faultThrownValue = Value();
        return;
    }
    std::string blk = traceBlock(origin, msg, shortTrace());
    nativeFault.on = false;
    // An engine defect is not the world's error: it stays in the log for the gates that count it.
    if (msg.rfind("vm defect: ", 0) != 0 && wantsWorldError(origin)) {
        Value e;
        try {
            e = exceptionOf(origin, msg, blk);
        } catch (const std::length_error&) {  // no id left for the /exception
            logBlock(blk);
            return;
        }
        callWorldError(origin, std::move(e), blk);
        return;
    }
    logBlock(blk);
}

std::string Interp::liveStacks(size_t maxTasks) {
    std::string out;
    size_t n = 0;
    for (auto& t : tasks_) {
        if (t->finished || !t->top) continue;
        if (++n > maxTasks) break;
        out += traceBlock(t->top, "task " + std::to_string(n) + ", wake " + std::to_string(t->wake)) + "\n";
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------
// The loop
// ---------------------------------------------------------------------------------------------------

Interp::RunResult Interp::runLoop(Task* t) {
    if (t->walk) return walkTick(t);
    Task* savedTask = curTask;
    curTask = t;
    Frame* f = t->top;
    const Ins* base = f->code->ins.data();
    const Ins* I = nullptr;
    Status st = Status::Ok;
    // A task that slept starts every activation on its stack with a fresh loop budget, a callee's sleep included.
    if (loopChecks_)
        for (Frame* g = f; g; g = g->caller) g->loops = 0;
    if (t->nativeWait) {
        QueryPoll q = host ? host->pollQuery(t->ticket) : QueryPoll{QueryPoll::Refused, {}, {}};
        if (q.state == QueryPoll::Pending) {
            sleepTask(t, 1);
            curTask = savedTask;
            return RunResult::Yielded;
        }
        t->nativeWait = false;
        t->ticket = 0;
        if (q.state == QueryPoll::Gone) {
            while (t->top) {
                Frame* dead = t->top;
                t->top = dead->caller;
                freeFrame(dead);
            }
            t->finished = true;
            t->result = Value();
            curTask = savedTask;
            return RunResult::Finished;
        }
        f->push(q.state == QueryPoll::Answered ? str(q.text) : Value());
    }

    if (t->netWait) {
        if (!t->netReply) {  // the request is still out: park until pollNet finds it done
            netWaiters_.push_back(t);
            curTask = savedTask;
            return RunResult::Yielded;
        }
        t->netWait = false;
        t->netId = 0;
        std::shared_ptr<NetReply> r = std::move(t->netReply);
        f->push(exportResult(*r));
    }

#if WITHIN_COMPUTED_GOTO
    static const void* tbl[kOpSpace];
    static bool init = false;
    if (!init) {
        for (auto& e : tbl) e = &&L_generic;
        tbl[OP_PUSHI16] = &&L_pushi16;
        tbl[OP_PUSHK] = &&L_pushk;
        tbl[OP_PUSHVAR] = &&L_pushvar;
        tbl[OP_SETVAR] = &&L_setvar;
        tbl[OP_JZ] = &&L_jz;
        tbl[OP_JMP] = &&L_jmp;
        tbl[OP_JMPLOOP] = &&L_jmp;
        tbl[OP_JT] = &&L_jt;
        tbl[OP_JF] = &&L_jf;
        tbl[OP_JTL] = &&L_jt;
        tbl[OP_JFL] = &&L_jf;
        tbl[OP_RET] = &&L_ret;
        tbl[OP_END] = &&L_end;
        tbl[OP_DBGFILE] = &&L_nop;
        tbl[OP_DBGLINE] = &&L_nop;
        tbl[OP_STMTMARK] = &&L_nop;
        tbl[OP_ADD] = &&L_add;
        tbl[OP_SUB] = &&L_sub;
        tbl[OP_LT] = &&L_lt;
        tbl[OP_GT] = &&L_gt;
        tbl[OP_LE] = &&L_le;
        tbl[OP_GE] = &&L_ge;
        tbl[OP_EQM] = &&L_eqm;
        init = true;
    }
#define NEXT()              \
    do {                    \
        I = base + f->ip++; \
        ++stats.instrs;     \
        PC_INS();           \
        goto* tbl[I->op];   \
    } while (0)
#else
#define NEXT() goto dispatch
#endif

// A backward jump looks at the memory cap's flag: a loop that never yields still reaches the stop.
#define MEMCAP_POLL()                                                                                \
    do {                                                                                             \
        if (__builtin_expect(gMemCapTripped.load(std::memory_order_relaxed), 0)) memCapCheck(*this); \
    } while (0)

#define LOOP_BACKEDGE()                                      \
    do {                                                     \
        MEMCAP_POLL();                                       \
        if (__builtin_expect(++f->loops >= kLoopLimit, 0)) { \
            f->loops = 0;                                    \
            if (loopYield(*f)) {                             \
                f->ip = I->a;                                \
                st = Status::Yield;                          \
                goto L_status;                               \
            }                                                \
        }                                                    \
    } while (0)

#define RELOAD()                    \
    do {                            \
        f = t->top;                 \
        base = f->code->ins.data(); \
    } while (0)

    NEXT();
#if !WITHIN_COMPUTED_GOTO
dispatch:
    I = base + f->ip++;
    ++stats.instrs;
    PC_INS();
    switch (I->op) {
        case OP_PUSHI16: goto L_pushi16;
        case OP_PUSHK: goto L_pushk;
        case OP_PUSHVAR: goto L_pushvar;
        case OP_SETVAR: goto L_setvar;
        case OP_JZ: goto L_jz;
        case OP_JMP:
        case OP_JMPLOOP: goto L_jmp;
        case OP_JT:
        case OP_JTL: goto L_jt;
        case OP_JF:
        case OP_JFL: goto L_jf;
        case OP_RET: goto L_ret;
        case OP_END: goto L_end;
        case OP_DBGFILE:
        case OP_DBGLINE:
        case OP_STMTMARK: goto L_nop;
        case OP_ADD: goto L_add;
        case OP_SUB: goto L_sub;
        case OP_LT: goto L_lt;
        case OP_GT: goto L_gt;
        case OP_LE: goto L_le;
        case OP_GE: goto L_ge;
        case OP_EQM: goto L_eqm;
        default: goto L_generic;
    }
#endif

L_nop:
    NEXT();

L_pushi16:
L_pushk:
    f->push(constant(I->k()));
    NEXT();

L_pushvar: {
    const VRNode& n = f->code->vr[I->a];
    if (n.kind == VK::Local) {
        f->push(f->slots()[n.idx]);
        NEXT();
    }
    {
        Value v;
        st = loadRef(*f, *f->code, static_cast<int32_t>(I->a), v);
        if (st == Status::Ok) f->push(std::move(v));
    }
    if (st != Status::Ok) goto L_status;
    NEXT();
}

L_setvar: {
    const VRNode& n = f->code->vr[I->a];
    if (n.kind == VK::Local) {
        f->slots()[n.idx] = f->pop();
        NEXT();
    }
    st = storeRef(*f, *f->code, static_cast<int32_t>(I->a), f->popStale());
    if (st != Status::Ok) goto L_status;
    NEXT();
}

L_jz: {
    bool take;
    {
        Value c = f->pop();
        take = truthy(c) == (I->aux == 0x0010 || I->aux == 0x00f9);
    }
    // The loop-flavoured modes (0xf9, 0xfa) are counted each time they run, taken or not: a typed `for(x in L)`
    // pays one for every element it skips and two for every element it visits.
    if (I->aux == 0x00f9 || I->aux == 0x00fa) {
        MEMCAP_POLL();
        if (__builtin_expect(++f->loops >= kLoopLimit, 0)) {
            f->loops = 0;
            if (loopYield(*f)) {
                f->ip = take ? I->a : f->ip;
                st = Status::Yield;
                goto L_status;
            }
        }
    }
    if (take) f->ip = I->a;
    NEXT();
}
L_jmp:
    if (I->a < f->ip) LOOP_BACKEDGE();
    f->ip = I->a;
    NEXT();
L_jt:
    if (f->condFlag) {
        if (I->a < f->ip) LOOP_BACKEDGE();
        f->ip = I->a;
    }
    NEXT();
L_jf:
    if (!f->condFlag) {
        if (I->a < f->ip) LOOP_BACKEDGE();
        f->ip = I->a;
    }
    NEXT();

L_add: {
    Value& b = f->stack[f->sp - 1];
    Value& a = f->stack[f->sp - 2];
    if (a.isNumber() && b.isNumber()) {
        a = Value::number(a.num() + b.num());
        --f->sp;
        NEXT();
    }
    goto L_generic;
}
L_sub: {
    Value& b = f->stack[f->sp - 1];
    Value& a = f->stack[f->sp - 2];
    if (a.isNumber() && b.isNumber()) {
        a = Value::number(a.num() - b.num());
        --f->sp;
        NEXT();
    }
    goto L_generic;
}
#define CMPOP(label, expr)                      \
    label: {                                    \
        Value& b = f->stack[f->sp - 1];         \
        Value& a = f->stack[f->sp - 2];         \
        if (a.isNumber() && b.isNumber()) {     \
            float x = a.num(), y = b.num();     \
            bool r = (expr);                    \
            a = Value::number(r ? 1.0f : 0.0f); \
            --f->sp;                            \
            f->condFlag = r;                    \
            NEXT();                             \
        }                                       \
        goto L_generic;                         \
    }
    CMPOP(L_lt, x < y)
    CMPOP(L_gt, x > y)
    CMPOP(L_le, x <= y)
    CMPOP(L_ge, x >= y)
#undef CMPOP

L_eqm:
    f->pop();
    NEXT();

L_end:
L_ret: {
    {
        Value rv;
        if (I->op == OP_RET) {
            rv = f->pop();
            f->dot = rv;
        } else {
            rv = f->dot;
        }
        if (f->flags & FF_NEWOBJ) rv = f->retOverride;
        Frame* c = f->caller;
        t->top = c;
        PC_CALL();
        freeFrame(f);
        ++stats.calls;
        if (!c) {
            t->finished = true;
            t->result = std::move(rv);
            curTask = savedTask;
            return RunResult::Finished;
        }
        c->push(std::move(rv));
    }
    RELOAD();
    NEXT();
}

L_generic: {
    OpFn fn = g_ops[I->op].fn;
    if (!fn) {
        st = I->op != kOpUnknown     ? defect(*f, "unimplemented opcode %#04x", unsigned(I->op))
             : I->aux == kNoTarget   ? raise(*f, "branch to a word that is not an instruction")
             : I->aux == kNoOperands ? defect(*f, "an instruction with too few operands")
                                     : defect(*f, "an instruction whose operands the disassembler cannot frame");
        goto L_status;
    }
#ifdef WITHIN_SANITIZED
    if (int64_t pops = 0, pushes = 0; !stackEffect(*f->code, *I, pops, pushes) || int64_t(f->sp) < pops) {
        std::fprintf(stderr, "opcode %#x has no stack effect, or a wrong one\n", unsigned(I->op));
        std::abort();
    } else {
        const int64_t before = f->sp;
        Frame* const at = f;
        const Ins ins = *I;
        st = fn(*this, *f, *I);
        const bool branched = ins.op == OP_AND || ins.op == OP_OR || ins.op == 0x13d || ins.op == 0x13e;
        if (st == Status::Ok && !branched && int64_t(at->sp) != before - pops + pushes) {
            std::fprintf(stderr, "opcode %#x left %u operands of %lld\n", unsigned(ins.op), at->sp, (long long)before);
            std::abort();
        }
    }
#else
    st = fn(*this, *f, *I);
#endif
    if (st == Status::Ok) NEXT();
    if (st == Status::Call) {
        RELOAD();
        NEXT();
    }
    goto L_status;
}

L_status:
    switch (st) {
        case Status::Yield:
            t->top = f;
            curTask = savedTask;
            return RunResult::Yielded;
        case Status::Call: RELOAD(); NEXT();
        case Status::Fault:
        case Status::Defect: {
            Frame* ff = faultFrame ? faultFrame : f;
            faultFrame = nullptr;
            if (st == Status::Fault) {
                ++stats.faults;
                if (faultHistOn_) noteFault(ff, faultMsg, findCatchFrame(t) != nullptr);
                if (Frame* cf = findCatchFrame(t)) {  // a try anywhere up the chain catches an engine fault
                    faultChain = false;
                    deliverCatch(t, cf, makeException(ff, faultMsg));
                    RELOAD();
                    NEXT();
                }
            } else {
                ++stats.defects;
            }
            if (st == Status::Defect) {
                if (std::find(defects.begin(), defects.end(), faultMsg) == defects.end()) defects.push_back(faultMsg);
                reportFault(ff, "vm defect: " + faultMsg);
            } else {
                reportFault(ff, faultMsg);
            }
            if (faultChain) {
                faultChain = false;
                while (t->top) {
                    Frame* c = t->top->caller;
                    Frame* dead = t->top;
                    t->top = c;
                    freeFrame(dead);
                }
                t->finished = true;
                t->result = Value();
                curTask = savedTask;
                return RunResult::Finished;
            }
            // The faulting proc dies; its caller resumes with null (or the object, for a `new`).
            {
                Value rv;
                if (ff->flags & FF_NEWOBJ) rv = ff->retOverride;
                Frame* c = ff->caller;
                t->top = c;
                freeFrame(ff);
                if (!c) {
                    t->finished = true;
                    t->result = std::move(rv);
                    curTask = savedTask;
                    return RunResult::Finished;
                }
                c->push(std::move(rv));
            }
            RELOAD();
            NEXT();
        }
        case Status::Ok: NEXT();
    }
    curTask = savedTask;
    return RunResult::Finished;
#undef NEXT
#undef RELOAD
}

// The proc-execution boundary. A C++ exception from a handler, or a fatal signal while one runs, fails the top
// frame like a vm defect: the log gets the runtime error and the DM stack, the caller resumes with null and
// the server keeps going. No progress between two faults means the recovery itself is faulting.
Interp::Try Interp::runTry(Task* t, RunResult& out, std::string& what) {
    try {
        out = runLoop(t);
        return Try::Done;
    } catch (const RebootUnwind&) { return Try::Unwound; } catch (const std::exception& e) {
        what = std::string("internal error: ") + e.what();
    } catch (...) { what = "internal error: unknown exception"; }
    return Try::Failed;
}

// Ends every activation but the outermost, whose call gets null (the object, for `new`).
void Interp::keepOutermost(Task* t) {
    Value rv;
    while (t->top->caller) {
        Frame* dead = t->top;
        rv = dead->flags & FF_NEWOBJ ? dead->retOverride : Value();
        t->top = dead->caller;
        freeFrame(dead);
    }
    t->top->push(std::move(rv));
}

// The Defect branch of runLoop's L_status for a task that run() has to fail from outside the loop: report the
// runtime error with the DM stack, end the top frame and give its caller null (the object, for `new`). True when
// that was the last frame.
bool Interp::failTop(Task* t) {
    Frame* ff = t->top;
    ++stats.defects;
    if (std::find(defects.begin(), defects.end(), faultMsg) == defects.end()) defects.push_back(faultMsg);
    reportFault(ff, "vm defect: " + faultMsg);
    if (faultChain) {
        faultChain = false;
        dropFrames(t);
        return true;
    }
    Value rv;
    if (ff->flags & FF_NEWOBJ) rv = ff->retOverride;
    Frame* c = ff->caller;
    t->top = c;
    freeFrame(ff);
    if (!c) {
        t->finished = true;
        t->result = std::move(rv);
        return true;
    }
    c->push(std::move(rv));
    return false;
}

void Interp::dropFrames(Task* t) {
    while (t->top) {
        Frame* dead = t->top;
        t->top = dead->caller;
        freeFrame(dead);
    }
    t->walk.reset();
    t->finished = true;
    t->result = Value();
}

// False when the task is over (`out` says how), true when run() should enter the loop again.
bool Interp::recoverFault(Task* t, Task* outer, std::string msg, RunResult& out) {
    ++internalFaults;
    curTask = t;
    faultFrame = nullptr;
    out = RunResult::Finished;
    if (t->walk) {  // a walk loop has no frames to fail: it ends
        walkLoops.erase(t->walk->ref);
        dropFrames(t);
        curTask = outer;
        return false;
    }
    bool over = true;
    if (t->top) {
        faultMsg = std::move(msg);
        try {
            over = failTop(t);
        } catch (...) { dropFrames(t); }  // reporting the fault faulted: the task is given up
    } else {
        dropFrames(t);
    }
    curTask = outer;
    return !over;
}

Interp::RunResult Interp::run(Task* t) {
    Task* outer = curTask;
    const bool nested = outer && outer->top && !ownStack_;
    ownStack_ = false;
    guard::Scope sc;
    const bool armed = guard::enabled();
    if (armed) guard::push(sc);
    struct Unlink {
        guard::Scope& s;
        bool on;
        ~Unlink() {
            if (on) guard::pop(s);
        }
    } popGuard{sc, armed};
    uint64_t lastFaultAt = ~uint64_t(0);
    for (;;) {
        RunResult out = RunResult::Finished;
        std::string what;
        int jumped = 0;
        if (armed) jumped = __builtin_setjmp(sc.buf);
        if (!jumped) {
            Try r = runTry(t, out, what);
            if (r == Try::Done) return out;
            if (r == Try::Unwound) {
                curTask = outer;
                faultFrame = nullptr;
                if (nested) {
                    dropFrames(t);
                    throw RebootUnwind{};
                }
                keepOutermost(t);
                continue;
            }
        }
        if (jumped) what = std::string("internal fault: ") + guard::signalName(sc.sig);
        if (stats.instrs == lastFaultAt) {  // the recovery faulted again: give the task up
            curTask = outer;
            faultFrame = nullptr;
            if (jumped) {
                guard::pop(sc);
                popGuard.on = false;
                std::signal(sc.sig, SIG_DFL);
                std::raise(sc.sig);
            }
            dropFrames(t);
            return RunResult::Finished;
        }
        lastFaultAt = stats.instrs;
        if (!recoverFault(t, outer, std::move(what), out)) return out;
    }
}

}  // namespace within::vm
