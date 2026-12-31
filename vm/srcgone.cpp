// What the deletion of an object does to the procs it is the src or usr of.
//
// An activation whose src is gone ends as soon as the call it is in returns, or at once if it waits itself, and its
// caller goes on with what `.` held. One that is not in a call goes on until it next makes one, sleeps or deletes
// something: what deleted its src was the Del() of something a statement let go of, or it had a `catch` block to run
// after its src had gone.
#include <algorithm>

#include "vm/host.h"
#include "vm/interp.h"
#include "vm/memcap.h"
#include "vm/opcodes.h"
#include "vm/ops.h"

namespace within::vm {

namespace {

bool isCall(uint16_t op) {
    switch (op) {
        case OP_CALL:
        case OP_CALL1C:
        case OP_MEMBERCALLK:
        case OP_MEMBERCALL:
        case OP_SUPER:
        case OP_SUPERARGS:
        case 0xc9:  // `..()` with named arguments
        case OP_SELFFWD:
        case OP_SELF:
        case OP_NEW:
        case 0xcf:  // `new` with named arguments
        case 0x2b:  // call()(), by name, by object and name, and their forms with an argument list
        case 0xb5:
        case 0xcb:
        case 0xcc: return true;
        default: return (op >= 0x86 && op <= 0x8a) || (op >= 0x11e && op <= 0x122);  // step() and its kin
    }
}

bool passesSrc(uint16_t op) {
    return op == OP_SUPER || op == OP_SUPERARGS || op == 0xc9 || op == OP_SELFFWD || op == OP_SELF;
}

bool srcGone(const Frame& f) { return f.src.tag() == Tag::Gone; }

// What an operator proc of the world's own may stand behind, and runs while the instruction does. An assignment is not
// among them: the Del() of what it lets go of is no call.
bool isOperator(uint16_t op) {
    return op == OP_OUTPUT || op == OP_OUTPUTFMT || op == OP_FORMAT || op == OP_POW || op == OP_LGET ||
           (op >= OP_EQB && op <= OP_MOD) || (op >= OP_BAND && op <= OP_SHR);
}

// Has the frame end at its next instruction. A body without an END, which no compiler writes, is left alone.
bool endNext(Frame& f) {
    const auto last = static_cast<uint32_t>(f.code->ins.size()) - 1;
    if (last == 0 || f.code->ins[last - 1].op != OP_END) return false;
    f.ip = last - 1;
    return true;
}

}  // namespace

// The instruction after the last one leads to runGone(), which goes on at `ip`.
void Interp::resumeGone(Frame& f, uint32_t ip) {
    f.goneIp = ip;
    f.ip = static_cast<uint32_t>(f.code->ins.size()) - 1;
}

// Whether the task waits in a queue; if not, its frames are those of native calls further up.
bool Interp::queued(const Task* t) const {
    auto at = sleeping_.find(t->wake);
    if (at != sleeping_.end() && std::find(at->second.begin(), at->second.end(), t) != at->second.end()) return true;
    return std::find(ready_.begin(), ready_.end(), t) != ready_.end() ||
           std::find(netWaiters_.begin(), netWaiters_.end(), t) != netWaiters_.end();
}

// References the engine owns and the del() walk must not look for, `own` of the caller's included: the receiver-style
// registers of frames and what their loops go over (the walk visits slots, stacks and globals, never these). One too
// many leaves a variable naming the dead object, one too few has the walk look through the whole heap. Notes the
// frames that have it as src, usr or the object of a `new`, or in a register, for killProcsOf.
uint32_t Interp::engineHolds(const Datum* d, uint32_t own) {
    uint64_t bits = Value::adopt(const_cast<Datum*>(d)).releaseBits();
    goneFrames_.clear();
    goneOf_ = d;
    // Once they account for every reference there is nothing left to look for. Most are the running task's.
    const uint32_t all = d->rc >= kDyingRc ? d->rc - kDyingRc : d->rc;
    uint32_t n = own;
    auto among = [&](const std::vector<Value>& l) {
        for (const Value& v : l) n += v.bits() == bits;
    };
    auto count = [&](Task* t) {
        for (Frame* fr = t->top; fr && n < all; fr = fr->caller) {
            const uint32_t before = n;
            for (const Value* r : {&fr->src, &fr->usr, &fr->retOverride, &fr->cached, &fr->elemIdx})
                n += r->bits() == bits;
            if (fr->regSaves) among(*fr->regSaves);
            if (n != before) goneFrames_.emplace_back(t, fr);
            if (fr->enums)
                for (const Enum& e : *fr->enums) among(e.items), among(e.vals);
        }
    };
    if (curTask) count(curTask);
    for (auto& t : tasks_) {
        if (n >= all) break;
        if (&*t != curTask) count(&*t);
    }
    return n;
}

void Interp::destroyDatum(Datum* d, uint32_t own) {
    const uint32_t holds = engineHolds(d, own);
    heap.destroyDatum(d, holds);
}

// Whether what a running frame is at is a call, or an instruction that runs an operator proc. A `del` sees to it itself.
bool Interp::inCall(const Frame* fr) const {
    if (fr->ip == 0) return true;  // not begun
    const uint16_t op = fr->code->ins[fr->ip - 1].op;
    if (isCall(op)) return true;
    if (op == OP_DEL) return false;
    for (auto& t : tasks_)
        for (const Frame* b = t->top; b; b = b->caller)
            if (b->traceParent == fr) return !(b->flags & FF_SPAWNED) && b->proc->name->view() != "Del";
    return false;
}

// The answer to what the task asked a player goes nowhere.
void Interp::dropQuestion(Task* t) {
    if (t->ticket && host) host->dropQuery(t->ticket);
    t->nativeWait = false;
    t->ticket = 0;
}

void Interp::killProcsOf(const Datum* d) {
    walkForget(d);
    if (goneOf_ != d) return;  // its count was zero: no frame names it
    goneOf_ = nullptr;
    std::vector<std::pair<size_t, Task*>> woken;  // with the place in its tick's queue
    std::vector<Frame*> resumed;
    for (auto [t, fr] : goneFrames_)
        if (fr == t->top && fr->src.isHeap() && fr->src.ptr() == d && (t == curTask || !queued(t)) && !inCall(fr))
            resumed.push_back(fr);
    for (auto [t, fr] : goneFrames_) {
        // `usr` and the registers read null from now on. The references move, so that the count engineHolds took stays
        // true and what native code further up has of the object stays valid.
        auto letGo = [&](Value& r, Value now) {
            if (r.isHeap() && r.ptr() == d) goneHeld_.push_back(std::move(r)), r = std::move(now);
        };
        for (Value* r : {&fr->usr, &fr->retOverride, &fr->elemIdx}) letGo(*r, Value());
        letGo(fr->cached, nullReceiver());
        if (fr->regSaves)
            for (Value& r : *fr->regSaves) letGo(r, nullReceiver());
        if (d->tag() == Tag::Turf) letGo(fr->src, Value());  // its procs go on without it
        if (!fr->src.isHeap() || fr->src.ptr() != d) continue;
        goneHeld_.push_back(std::move(fr->src));
        fr->src = Value::immediate(Tag::Gone, 0);
        const uint32_t at = fr->ip;
        if (std::find(resumed.begin(), resumed.end(), fr) != resumed.end()) {
            resumeGone(*fr, at);
            continue;
        }
        if (!endNext(*fr)) continue;
        fr->goneIp = at;
        if (fr != t->top || t == curTask || !queued(t)) continue;
        dropQuestion(t);
        auto q = sleeping_.find(t->wake);
        if (q == sleeping_.end()) continue;
        auto place = std::find(q->second.begin(), q->second.end(), t);
        if (place != q->second.end()) woken.emplace_back(place - q->second.begin(), t);
    }
    goneFrames_.clear();
    // What slept runs next, in the order it would have woken.
    std::sort(woken.begin(), woken.end(), [](const auto& a, const auto& b) {
        return std::pair(a.second->wake, a.first) < std::pair(b.second->wake, b.first);
    });
    for (auto& [place, t] : woken) {
        auto q = sleeping_.find(t->wake);
        q->second.erase(std::find(q->second.begin(), q->second.end(), t));
        if (q->second.empty()) sleeping_.erase(q);
        ready_.push_back(t);
    }
}

void Interp::endGone(Frame& f) {
    if (srcGone(f)) endNext(f);
}

// Runs a frame whose src is gone up to its next call or sleep, which ends it.
Status Interp::runGone(Frame& f) {
    f.ip = f.goneIp;
    f.goneIp = 1;  // still gone, but running
    const std::vector<Ins>& ins = f.code->ins;
    for (;;) {
        const uint32_t at = f.ip++;
        const Ins& i = ins[at];
        if (i.op == kOpUnknown && f.goneIp > 1) {  // another object it had as src since is gone too
            f.ip = f.goneIp;
            f.goneIp = 1;
            continue;
        }
        const OpFn fn = handlers[i.op];
        if (i.op == OP_END || i.op == OP_RET || !fn) {  // the loop's own business
            f.ip = at;
            if (!fn) f.goneIp = 0;
            return Status::Call;
        }
        ++stats.instrs;
        if (i.op == OP_SPAWN && srcGone(f)) {
            f.pop();
            f.ip = i.a;
            continue;
        }
        if (i.op == OP_SLEEP && srcGone(f) && f.top().isNumber() && f.top().num() >= 0) {
            endNext(f);
            return Status::Call;
        }
        if (passesSrc(i.op) && srcGone(f) && (!(f.flags & FF_BYNAME) || i.op == OP_SELF || i.op == OP_SELFFWD)) {
            // `..()` or `.()`, which would run for the same src; the `..()` of a proc begun by name faults
            endNext(f);
            return Status::Call;
        }
        const uint64_t calls = stats.calls;
        const Status st = fn(*this, f, i);
        if (st == Status::Yield) {
            dropQuestion(curTask);
            endNext(f);
            return st;
        }
        if (st == Status::Call && curTask->top->caller != &f) return st;  // it threw: a `catch` runs, its own perhaps
        if (st == Status::Call || (st == Status::Ok && (isCall(i.op) || (stats.calls != calls && isOperator(i.op))))) {
            if (!srcGone(f))
                f.goneIp = 0;  // it has another src
            else
                endNext(f);
            return Status::Call;
        }
        if (st != Status::Ok) return st;
        if (f.ip <= at) {
            if (gMemCapTripped.load(std::memory_order_relaxed)) memCapCheck(*this);
            if (++f.loops >= kLoopLimit) {
                f.loops = 0;
                if (loopYield(f)) {
                    resumeGone(f, f.ip);
                    return Status::Yield;
                }
            }
        }
    }
}

// A `catch` block runs whether or not the proc's src is gone.
void Interp::caughtGone(Frame& f) {
    if (srcGone(f))
        resumeGone(f, f.ip);
    else
        f.goneIp = 0;
}

}  // namespace within::vm
