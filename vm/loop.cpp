// The run loop, and the choice of the path each decoded instruction takes through it. See docs/NATIVE-COMPILATION.md,
// "The decoded form".
//
// A path does the work of one instruction or of several in a row. It looks at the operands first; when they are not of
// the kind it is for, it changes nothing and hands the first instruction to the path that takes only that one, so an
// error, a sleep or a Del() always finds the frame as the single instructions leave it. The instructions behind the first
// keep their own paths, for a branch that lands on them.
#include <algorithm>
#include <cstddef>

#include "host.h"
#include "interp.h"
#include "memcap.h"
#include "opcodes.h"
#include "ops.h"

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

#ifdef WITHIN_PROCCOUNT
extern std::vector<unsigned long long> gProcInstrs, gProcCalls;
#endif

namespace {

// The operands of a path for two operands, by where they are: t the operand stack, k the instruction's constant, w a word
// of the frame (a local, an argument, src, usr or `.`).
#define SHAPES(X, name) X(name##_tt) X(name##_tk) X(name##_tw) X(name##_wk) X(name##_ww)
// clang-format off
#define PATHS(X) \
    X(generic) X(nop) X(nop2) X(pushn) X(pushk) X(pushw) X(pushf) X(pushff) X(pushbf) X(pushg) X(pushrecv) \
    X(pushvar) X(setl) X(setw) X(setf) X(setbf) X(setvar) X(nsetl) X(nsetw) X(jz) X(jmp) X(jmpback) X(jmpfor) \
    X(jt) X(jf) X(andor) X(ret) X(kret) X(end) X(eqm) X(eqb) X(eqa) X(ne) X(lt) X(gt) X(le) X(ge) X(isnull) \
    X(knot) X(jz_w) X(andor_w) X(not_t) X(not_w) X(isnull_t) X(isnull_w) X(istype_t) X(istype_w) \
    SHAPES(X, add) SHAPES(X, sub) SHAPES(X, mul) SHAPES(X, div) SHAPES(X, mod) SHAPES(X, band) SHAPES(X, jlt) \
    SHAPES(X, jgt) SHAPES(X, jle) SHAPES(X, jge) SHAPES(X, jne) SHAPES(X, jeq) X(forrange) X(nextset) X(compw) \
    X(compw_k) X(compw_w) X(compf) X(compbf) X(incw) X(incf) X(incbf) X(lget) X(lget_ww) X(call) X(mcall) \
    X(super)
// clang-format on

enum Path : uint8_t {
#define X(name) P_##name,
    PATHS(X)
#undef X
        P_COUNT
};
static_assert(P_COUNT <= 256);

using Bits = uint64_t;  // a Value's bits, borrowed or owned as the code says

constexpr Bits kNumTop = uint64_t(Tag::Number) << 24;
inline bool isNum(Bits v) { return v >> 32 == kNumTop; }
inline bool isHeap(Bits v) { return static_cast<int64_t>(v) < 0; }
inline float numAt(Bits v) { return std::bit_cast<float>(static_cast<uint32_t>(v)); }
inline Bits numBits(float x) { return uint64_t(Tag::Number) << 56 | std::bit_cast<uint32_t>(x); }
inline Bits flagBits(bool b) { return b ? numBits(1.0f) : numBits(0.0f); }
inline HeapObject* objectAt(Bits v) { return reinterpret_cast<HeapObject*>(v & 0x00ffffffffffffffULL); }
inline void keep(Bits v) {
    if (isHeap(v)) detail::incref(objectAt(v));
}
// A counted thing with vars: neither text nor a list.
inline bool isThing(Bits v) {
    return isHeap(v) && v >> 56 != (0x80 | uint64_t(Tag::String)) && v >> 56 != (0x80 | uint64_t(Tag::List));
}
inline Datum* thingAt(Bits v) { return static_cast<Datum*>(objectAt(v)); }
inline bool isListBits(Bits v) { return v >> 56 == (0x80 | uint64_t(Tag::List)); }
inline bool truthyBits(Bits v) {
    if (isNum(v) || !v) return static_cast<uint32_t>(v) << 1 != 0;
    if (v >> 56 == (0x80 | uint64_t(Tag::String))) return static_cast<DmString*>(objectAt(v))->len() != 0;
    return true;
}
// Whether two references count something that goes when `v` does.
inline bool lastRef(Bits v) { return isHeap(v) && objectAt(v)->rc == 1; }

// The var a site names, when the thing's slot tells all there is to it; else null.
inline const Value* siteValue(Interp& in, const Datum* d, const VRNode& n) {
    if (d->frozen() || (d->type() != n.cacheType && (n.traits & NT_COMPUTED || !in.siteSlot(d, n)))) return nullptr;
    return d->at(n.cacheSlot, n.hint);
}
// Whether a store there does nothing but keep the value; the site then knows the slot.
inline bool siteWritable(Interp& in, const Datum* d, const VRNode& n) {
    return !d->frozen() && (d->type() == n.cacheType || in.siteSlot(d, n)) && n.traits & NT_WRITE;
}

// What a thing without a slot for it works out (loc, x, y, z, type), and a list's len: the owned bits, or false.
bool madeField(Interp& in, Bits recv, const VRNode& n, Bits& out) {
    if (isListBits(recv)) {
        if (n.name != in.prog.nm.len) return false;
        out = numBits(static_cast<float>(static_cast<const List*>(objectAt(recv))->size()));
        return true;
    }
    Value v;
    if (!(n.traits & NT_COMPUTED) || !isThing(recv) || thingAt(recv)->frozen() || !in.computedVar(thingAt(recv), n, v))
        return false;
    out = v.releaseBits();
    return true;
}

// `a % b` where both are whole numbers of 32 bits once truncated and b is neither 0 nor -1.
inline bool modNumbers(float a, float b, float& out) {
    constexpr float kEnd = 2147483648.0f;
    if (!(a > -kEnd && a < kEnd && b > -kEnd && b < kEnd)) return false;
    const auto x = static_cast<int32_t>(a), y = static_cast<int32_t>(b);
    if (static_cast<uint32_t>(y) + 1 <= 1) return false;
    out = static_cast<float>(x % y);
    return true;
}

// The proc a member call at this site reaches on type `t`; null where the handler has more to look at.
ProcInfo* memberProc(const Program& prog, const Ins& i, const VRNode& rn, uint32_t t) {
    if (prog.isOwnType(t)) return nullptr;
    const DmString* name = i.aux < 2 ? prog.codeString(i.b) : prog.globalProcName(i.b);
    ProcInfo* p = name ? prog.findProc(static_cast<int>(t), name) : nullptr;
    if (!p || p->ofIcon) return nullptr;
    if (t < 0xffff) rn.cacheSlot = static_cast<uint16_t>(t), rn.cacheProc = p;
    return p;
}

constexpr uint32_t frameWord(size_t offset) { return static_cast<uint32_t>(offset / 8); }

// ---- choosing the paths ----

struct Linker {
    Code& c;
    const ProcInfo& p;
    const Program& prog;

    size_t left(size_t i) const { return c.ins.size() - 1 - i; }  // instructions after it, the ending one aside
    bool is(size_t i, uint16_t op) const { return i + 1 < c.ins.size() && c.ins[i].op == op; }
    const VRNode& node(const Ins& i) const { return c.vr[i.a]; }
    bool pushWord(size_t i) const { return is(i, OP_PUSHVAR) && node(c.ins[i]).word; }
    bool pushConst(size_t i) const { return is(i, OP_PUSHK) || is(i, OP_PUSHI16); }
    bool pushNumber(size_t i) const { return pushConst(i) && isNum(c.ins[i].k()); }
    bool setLocal(size_t i) const { return is(i, OP_SETVAR) && node(c.ins[i]).kind == VK::Local; }

    void words() {
        for (VRNode& n : c.vr) {
            size_t w = 0;
            switch (n.kind) {
                case VK::Usr: w = frameWord(offsetof(Frame, usr)); break;
                case VK::Src: w = frameWord(offsetof(Frame, src)); break;
                case VK::Dot: w = frameWord(offsetof(Frame, dot)); break;
                case VK::Local: w = frameWord(sizeof(Frame)) + size_t(n.idx); break;
                case VK::Arg:  // one past the declared ones may not be there
                    if (n.idx < p.nargs) w = frameWord(sizeof(Frame)) + size_t(p.nlocals) + n.idx;
                    break;
                default: break;
            }
            n.word = static_cast<uint16_t>(w < 0x10000 ? w : 0);
        }
    }

    // The word of what holds the receiver of a plain field, or 0.
    uint32_t fieldBase(const VRNode& n) const {
        return n.kind == VK::Field && n.name ? c.vr[static_cast<size_t>(n.sub)].word : 0;
    }

    // Whether the receiver of a plain field is itself a field of what a word of the frame holds, or of a global.
    bool fieldOfField(const VRNode& n) const {
        if (n.kind != VK::Field || !n.name) return false;
        const VRNode& b = c.vr[static_cast<size_t>(n.sub)];
        return b.kind == VK::Global || fieldBase(b);
    }

    // Whether instruction i can end a path with a test: a branch on the operand the test leaves.
    bool branch(size_t i) const { return is(i, OP_JZ) || is(i, OP_AND) || is(i, OP_OR); }

    // A comparison and how many instructions on the branch that reads its answer is; 0 when none does.
    uint32_t toBranch(size_t i) const {
        if (!is(i, OP_EQA)) return branch(i + 1) ? 1 : 0;
        if (!is(i + 1, OP_EQM)) return 0;
        if ((is(i + 2, OP_JF) || is(i + 2, OP_JT)) && c.ins[i + 2].a > i + 2) return 2;
        return is(i + 2, OP_EQB) && branch(i + 3) ? 3 : 0;
    }

    uint8_t single(size_t at) const {
        const Ins& i = c.ins[at];
        switch (i.op) {
            case OP_DBGFILE:
            case OP_DBGLINE:
            case OP_STMTMARK: return is(at + 1, OP_DBGLINE) ? P_nop2 : P_nop;
            case OP_JZ: return P_jz;
            case OP_JMP:
            case OP_JMPLOOP: return i.a <= at ? P_jmpback : P_jmp;
            case OP_JT:
            case OP_JTL: return P_jt;
            case OP_JF:
            case OP_JFL: return P_jf;
            case OP_RET: return P_ret;
            case OP_END: return P_end;
            default: break;
        }
        if (!c.regular) return P_generic;
        switch (i.op) {
            case OP_PUSHI16:
            case OP_PUSHK: return isHeap(i.k()) ? P_pushk : P_pushn;
            case OP_PUSHVAR: {
                const VRNode& n = node(i);
                return n.word                     ? P_pushw
                       : fieldBase(n)             ? P_pushf
                       : fieldOfField(n)          ? P_pushff
                       : n.kind == VK::BareField  ? P_pushbf
                       : n.kind == VK::Global     ? P_pushg
                       : n.kind == VK::BareMember ? P_pushrecv
                                                  : P_pushvar;
            }
            case OP_SETVAR: {
                const VRNode& n = node(i);
                return n.word                    ? n.kind == VK::Local ? P_setl : P_setw
                       : fieldBase(n)            ? P_setf
                       : n.kind == VK::BareField ? P_setbf
                                                 : P_setvar;
            }
            case OP_AND:
            case OP_OR: return P_andor;
            case OP_EQM: return P_eqm;
            case OP_EQB: return P_eqb;
            case OP_EQA: return P_eqa;
            case OP_NE: return P_ne;
            case OP_LT: return P_lt;
            case OP_GT: return P_gt;
            case OP_LE: return P_le;
            case OP_GE: return P_ge;
            case OP_ISNULL: return P_isnull;
            case OP_NOT: return P_knot;
            case OP_ADD: return P_add_tt;
            case OP_SUB: return P_sub_tt;
            case OP_MUL: return P_mul_tt;
            case OP_DIV: return P_div_tt;
            case OP_MOD: return P_mod_tt;
            case OP_BAND: return P_band_tt;
            case OP_FORRANGE: return node(i).kind == VK::Local && node(i).word ? P_forrange : P_generic;
            case OP_ADDA:
            case 0x46:
            case 0x47:
            case 0x48:
            case OP_INC:
            case OP_DEC: {
                const VRNode& n = node(i);
                const bool inc = i.op == OP_INC || i.op == OP_DEC;
                if (n.word) return inc ? P_incw : P_compw;
                if (fieldBase(n)) return inc ? P_incf : P_compf;
                return n.kind != VK::BareField ? P_generic : inc ? P_incbf : P_compbf;
            }
            case OP_LGET: return P_lget;
            case OP_CALL: return i.b != 0xffff && i.a < prog.procs.size() ? P_call : P_generic;
            case OP_SUPER:
            case OP_SUPERARGS: return i.op == OP_SUPER || i.a != 0xffff ? P_super : P_generic;
            case OP_MEMBERCALLK:
            case OP_MEMBERCALL: return memberPath(i);
            default: return P_generic;
        }
    }

    uint8_t memberPath(const Ins& i) const {
        if (i.c == 0xffff || i.aux == 1 || i.aux == 3) return P_generic;
        const VRNode& rn = node(i);
        if (rn.kind == VK::BareMember) return P_mcall;
        if (rn.kind != VK::Field || rn.name || rn.sub < 0) return P_generic;
        const VRNode& b = c.vr[static_cast<size_t>(rn.sub)];
        if (b.word || b.kind == VK::Global) return P_mcall;
        return fieldBase(b) && b.name != prog.nm.contents ? P_mcall
                                                          : P_generic;  // x.contents.Add() is a case of its own
    }

    // The place of a path in its row of shapes.
    static int shapes(int tt, int shape) { return tt + shape; }

    // The path of a comparison (its row's first path) with the branch behind it.
    int compare(size_t i) const {
        if (!toBranch(i)) return -1;
        switch (c.ins[i].op) {
            case OP_LT: return P_jlt_tt;
            case OP_GT: return P_jgt_tt;
            case OP_LE: return P_jle_tt;
            case OP_GE: return P_jge_tt;
            case OP_NE: return P_jne_tt;
            case OP_EQA: return P_jeq_tt;
            default: return -1;
        }
    }
    int arithmetic(size_t i) const {
        if (i + 1 >= c.ins.size()) return -1;
        switch (c.ins[i].op) {
            case OP_ADD: return P_add_tt;
            case OP_SUB: return P_sub_tt;
            case OP_MUL: return P_mul_tt;
            case OP_DIV: return P_div_tt;
            case OP_MOD: return P_mod_tt;
            case OP_BAND: return P_band_tt;
            default: return -1;
        }
    }
    // The path of the binary instruction at i with its operands so placed, or -1. Arithmetic, `<` and the like take only
    // number constants.
    int binary(size_t i, int shape, bool number) const {
        int row = arithmetic(i);
        if (row >= 0) return number ? shapes(row, shape) : -1;
        row = compare(i);
        if (row < 0) return -1;
        return number || row == P_jne_tt || row == P_jeq_tt ? shapes(row, shape) : -1;
    }

    int several(size_t i) const {
        const bool w = pushWord(i), k = pushConst(i), k1 = pushConst(i + 1);
        if (w) {
            if (k1)
                if (int r = binary(i + 2, 3, pushNumber(i + 1)); r >= 0) return r;
            if (pushWord(i + 1)) {
                if (int r = binary(i + 2, 4, true); r >= 0) return r;
                if (is(i + 2, OP_LGET)) return P_lget_ww;
            }
            if (k1 && is(i + 2, 0x7d) && branch(i + 3)) return P_istype_w;
            if (int r = binary(i + 1, 2, true); r >= 0) return r;
            if (is(i + 1, OP_JZ)) return P_jz_w;
            if (is(i + 1, OP_AND) || is(i + 1, OP_OR)) return P_andor_w;
            if (is(i + 1, OP_NOT) && branch(i + 2)) return P_not_w;
            if (is(i + 1, OP_ISNULL) && branch(i + 2)) return P_isnull_w;
            if (compound(i + 1)) return P_compw_w;
        }
        if (k) {
            if (int r = binary(i + 1, 1, pushNumber(i)); r >= 0) return r;
            if (is(i + 1, 0x7d) && branch(i + 2)) return P_istype_t;
            if (!isHeap(c.ins[i].k()) && is(i + 1, OP_SETVAR) && node(c.ins[i + 1]).word)
                return setLocal(i + 1) ? P_nsetl : P_nsetw;
            if (pushNumber(i) && compound(i + 1)) return P_compw_k;
            if (is(i + 1, OP_RET)) return P_kret;
        }
        if (is(i, OP_NOT) && branch(i + 1)) return P_not_t;
        if (is(i, OP_ISNULL) && branch(i + 1)) return P_isnull_t;
        if (is(i, OP_MODEDISP) && setLocal(i + 1) && node(c.ins[i + 1]).word && is(i + 2, OP_JF)) return P_nextset;
        return compare(i);
    }
    bool compound(size_t i) const { return (is(i, OP_ADDA) || is(i, 0x46)) && node(c.ins[i]).word; }

    // Puts what a path reads into fields its instruction does not use.
    void operands(size_t at) {
        Ins& i = c.ins[at];
        switch (i.op) {
            case OP_JZ:
                i.b = i.aux == 0x10 || i.aux == 0xf9;  // branches on true
                i.c = i.aux == 0xf9 || i.aux == 0xfa;  // counted as a loop's jump
                break;
            case OP_JT:
            case OP_JF: i.b = i.op == OP_JT; break;
            case OP_AND:
            case OP_OR:
                i.b = i.op == OP_OR;
                i.c = 2;  // the operand stays when it branches
                break;
            case OP_FORRANGE: i.c = node(i).word; break;
            case OP_INC:
            case OP_DEC: i.c = std::bit_cast<uint32_t>(i.op == OP_INC ? 1.0f : -1.0f); [[fallthrough]];
            case OP_PUSHVAR:
            case OP_SETVAR:
            case OP_ADDA:
            case 0x46:
            case 0x47:
            case 0x48: i.b = node(i).word ? node(i).word : fieldBase(node(i)); break;
            case OP_EQA:
            case OP_NE:
            case OP_LT:
            case OP_GT:
            case OP_LE:
            case OP_GE: i.a = toBranch(at); break;
            default: break;
        }
    }

    void run() {
        words();
        const size_t n = c.ins.size() - 1;
        for (size_t i = 0; i < n; ++i) operands(i);
        for (size_t i = 0; i < n; ++i) {
            const int r = c.regular ? several(i) : -1;
            c.ins[i].run = r >= 0 ? static_cast<uint8_t>(r) : single(i);
        }
        for (size_t i = 0; i < n; ++i)
            if (c.ins[i].run == P_jmpback && c.ins[c.ins[i].a].run == P_forrange) c.ins[i].run = P_jmpfor;
    }
};

}  // namespace

void linkCode(Code& c, const ProcInfo& p, const Program& prog) { Linker{c, p, prog}.run(); }

// What a member of the loop may keep in a variable between two instructions: `f` and its instructions, `ip` (always in
// the frame as well), the top of the operand stack `S` and the instructions counted since the last SYNC(). Everything
// that can look at the frame or run DM code comes after a SYNC(). A Value of its own ends in a block before NEXT(): a
// computed goto runs no destructors.
Interp::RunResult Interp::runLoop(Task* t) {
    if (t->walk) return walkTick(t);
    Task* savedTask = curTask;
    curTask = t;
    Frame* f = t->top;
    Status st = Status::Ok;
    std::vector<Ins> moved;  // see MOVED()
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

    const Ins* base = nullptr;
    const Ins* I = nullptr;
    Bits* S = nullptr;
    uint32_t ip = 0;
    uint64_t count = 0;

#if WITHIN_COMPUTED_GOTO
    static const void* const paths[] = {
#define X(name) &&L_##name,
        PATHS(X)
#undef X
    };
#define DISPATCH() goto* paths[I->run]
#else
#define DISPATCH() goto dispatch
#endif

#ifdef WITHIN_PROCCOUNT
#define PC_INS(n) (f->proc && f->proc->gid < gProcInstrs.size() ? (void)(gProcInstrs[f->proc->gid] += (n)) : (void)0)
#define PC_CALL() (f->proc && f->proc->gid < gProcCalls.size() ? (void)++gProcCalls[f->proc->gid] : (void)0)
#else
#define PC_INS(n) ((void)0)
#define PC_CALL() ((void)0)
#endif

#define NEXT()         \
    do {               \
        I = base + ip; \
        f->ip = ++ip;  \
        ++count;       \
        PC_INS(1);     \
        DISPATCH();    \
    } while (0)
// The path has done the work of n more instructions.
#define TAKEN(n)      \
    do {              \
        ip += (n);    \
        f->ip = ip;   \
        count += (n); \
        PC_INS(n);    \
    } while (0)
#define SYNC()                                                                \
    do {                                                                      \
        f->sp = static_cast<uint32_t>(S - reinterpret_cast<Bits*>(f->stack)); \
        stats.instrs += count;                                                \
        count = 0;                                                            \
    } while (0)
#define LOAD()                                         \
    do {                                               \
        S = reinterpret_cast<Bits*>(f->stack) + f->sp; \
        ip = f->ip;                                    \
    } while (0)
#define RELOAD()                    \
    do {                            \
        f = t->top;                 \
        base = f->code->ins.data(); \
        LOAD();                     \
    } while (0)

#define WORD(i) (reinterpret_cast<Bits*>(f)[i])
// After something was let go of: a Del() may have taken the src of this very proc and moved its place (srcgone.cpp). The
// path under way ends as it would have, and the instruction taken next, wherever it is, is the one the proc was moved to.
#define MOVED()                                                     \
    do {                                                            \
        if (f->goneIp && f->ip != ip) [[unlikely]] {                \
            moved.assign(f->code->ins.size(), f->code->ins[f->ip]); \
            base = moved.data();                                    \
        }                                                           \
    } while (0)
// Lets go of an owned reference that is no longer in the frame.
#define DROP(v)                                          \
    do {                                                 \
        if (const Bits gone_ = (v); isHeap(gone_)) {     \
            HeapObject* const o_ = objectAt(gone_);      \
            if (detail::decrefIsZero(o_)) [[unlikely]] { \
                SYNC();                                  \
                detail::onZero(o_);                      \
                MOVED();                                 \
            }                                            \
        }                                                \
    } while (0)
// Stores an owned value in a slot, then lets go of what was there.
#define PUT(slot, v)              \
    do {                          \
        const Bits was_ = (slot); \
        (slot) = (v);             \
        DROP(was_);               \
    } while (0)
#define PUSH(v)                 \
    do {                        \
        const Bits top_ = S[0]; \
        S[0] = (v);             \
        ++S;                    \
        DROP(top_);             \
    } while (0)
// A slot above the operands may still hold what a store left there, and a push is what lets go of it. A path that saves
// itself a push asks first.
#define CLEAR1() (!isHeap(S[0]))
#define CLEAR2() (!isHeap(S[0] | S[1]))

// A backward jump looks at the memory cap's flag: a loop that never yields still reaches the stop.
#define MEMCAP_POLL()                                                      \
    do {                                                                   \
        if (gMemCapTripped.load(std::memory_order_relaxed)) [[unlikely]] { \
            SYNC();                                                        \
            memCapCheck(*this);                                            \
        }                                                                  \
    } while (0)
#define COUNT_JUMP(to)                               \
    do {                                             \
        MEMCAP_POLL();                               \
        if (++f->loops >= kLoopLimit) [[unlikely]] { \
            f->loops = 0;                            \
            SYNC();                                  \
            if (loopYield(*f)) {                     \
                f->ip = (to);                        \
                st = Status::Yield;                  \
                goto L_status;                       \
            }                                        \
        }                                            \
    } while (0)
// The branch J on the answer r. The loop-flavoured modes (0xf9, 0xfa) are counted each time they run, taken or not: a
// typed `for(x in L)` pays one for every element it skips and two for every element it visits.
#define BRANCH(r, J)                           \
    do {                                       \
        const bool r_ = (r);                   \
        const bool go_ = r_ == ((J)->b != 0);  \
        if ((J)->c) {                          \
            if ((J)->c == 2) {                 \
                if (go_) *S++ = flagBits(r_);  \
            } else {                           \
                COUNT_JUMP(go_ ? (J)->a : ip); \
            }                                  \
        }                                      \
        if (go_) ip = (J)->a;                  \
        NEXT();                                \
    } while (0)

    RELOAD();
    NEXT();
#if !WITHIN_COMPUTED_GOTO
dispatch:
    switch (I->run) {
#define X(name) \
    case P_##name: goto L_##name;
        PATHS(X)
#undef X
    }
#endif

L_nop2:
    TAKEN(1);
L_nop:
    NEXT();

    // ---- pushes and stores ----

L_pushk:
    keep(I->k());
L_pushn:
    PUSH(I->k());
    NEXT();
L_pushw: {
    const Bits v = WORD(I->b);
    keep(v);
    PUSH(v);
    NEXT();
}
L_pushg: {
    if (f->code->vr[I->a].idx >= globals.size()) goto L_generic;
    const Bits v = globals[f->code->vr[I->a].idx].bits();
    keep(v);
    PUSH(v);
    NEXT();
}

// The thing a field's receiver word holds goes into the receiver register, unless letting go of the last one there runs
// something. `slow` is where the instruction goes otherwise.
#define TO_REGISTER(recv, slow)                                   \
    do {                                                          \
        if (const Bits was_ = f->cached.bits(); was_ != (recv)) { \
            if (lastRef(was_)) [[unlikely]]                       \
                goto slow;                                        \
            keep(recv);                                           \
            f->cached.releaseBits();                              \
            f->cached = Value::fromBits(recv);                    \
            if (isHeap(was_)) detail::decref(objectAt(was_));     \
        }                                                         \
    } while (0)

// The var `n` of the thing `recv`, which goes into the receiver register where `reg` says so.
#define PUSH_FIELD(recv, n, reg)                                                       \
    {                                                                                  \
        const Value* v = isThing(recv) ? siteValue(*this, thingAt(recv), n) : nullptr; \
        Bits got;                                                                      \
        if (v) [[likely]] {                                                            \
            reg;                                                                       \
            got = v->bits();                                                           \
            keep(got);                                                                 \
        } else {                                                                       \
            if (f->cached.isHeap() && lastRef(f->cached.bits())) goto L_pushvar;       \
            if (!madeField(*this, recv, n, got)) goto L_pushvar;                       \
            reg;                                                                       \
        }                                                                              \
        PUSH(got);                                                                     \
        NEXT();                                                                        \
    }
L_pushf: {
    const Bits recv = WORD(I->b);
    const VRNode& n = f->code->vr[I->a];
    PUSH_FIELD(recv, n, TO_REGISTER(recv, L_pushvar))
}
L_pushff: {
    const VRNode& n = f->code->vr[I->a];
    const VRNode& on = f->code->vr[static_cast<size_t>(n.sub)];
    Bits recv;
    if (on.kind == VK::Global) {
        if (on.idx >= globals.size()) goto L_pushvar;
        recv = globals[on.idx].bits();
    } else {
        const Bits holder = WORD(f->code->vr[static_cast<size_t>(on.sub)].word);
        if (!isThing(holder)) goto L_pushvar;
        const Value* held = siteValue(*this, thingAt(holder), on);
        if (!held) goto L_pushvar;
        recv = held->bits();
    }
    PUSH_FIELD(recv, n, TO_REGISTER(recv, L_pushvar))
}
L_pushbf: {
    const Bits recv = f->cached.isNull() ? f->src.bits() : f->cached.bits();
    const VRNode& n = f->code->vr[I->a];
    PUSH_FIELD(recv, n, (void)0)
}
L_pushrecv: {  // `a.`, the receiver register; what holds the place of a null there stands for one
    Bits v = f->cached.isNull() ? f->src.bits() : f->cached.bits();
    if (v >> 56 == 0x7d) v = 0;
    keep(v);
    PUSH(v);
    NEXT();
}
L_pushvar: {
    SYNC();
    {
        Value v;
        st = loadRef(*f, *f->code, static_cast<int32_t>(I->a), v);
        if (st == Status::Ok) f->push(std::move(v));
    }
    if (st != Status::Ok) goto L_status;
    LOAD();
    NEXT();
}

L_setl: {
    const Bits v = *--S;
    *S = 0;
    PUT(WORD(I->b), v);
    NEXT();
}
L_setw: {  // what is not a local leaves its operand behind
    if (!f->argsList.isNull()) [[unlikely]]
        goto L_setvar;
    const Bits v = *--S;
    keep(v);
    PUT(WORD(I->b), v);
    NEXT();
}
L_nsetl:
    if (!CLEAR1()) goto L_pushn;
    TAKEN(1);
    PUT(WORD(I[1].b), I->k());
    NEXT();
L_nsetw:
    if (!CLEAR1() || !f->argsList.isNull()) goto L_pushn;
    TAKEN(1);
    PUT(WORD(I[1].b), I->k());
    NEXT();
L_setf: {
    const Bits recv = WORD(I->b);
    const VRNode& n = f->code->vr[I->a];
    if (!isThing(recv)) goto L_setvar;
    Datum* const d = thingAt(recv);
    if (!siteWritable(*this, d, n)) goto L_setvar;
    TO_REGISTER(recv, L_setvar);
    --S;
    SYNC();
    {
        const Value held = f->cached;
        d->set(n.cacheSlot, f->stack[f->sp]);
    }
    MOVED();
    NEXT();
}
L_setbf: {
    const Bits recv = f->cached.isNull() ? f->src.bits() : f->cached.bits();
    const VRNode& n = f->code->vr[I->a];
    if (!isThing(recv)) goto L_setvar;
    Datum* const d = thingAt(recv);
    if (!siteWritable(*this, d, n)) goto L_setvar;
    --S;
    SYNC();
    {
        const Value held = Value::of(d);
        d->set(n.cacheSlot, f->stack[f->sp]);
    }
    MOVED();
    NEXT();
}
L_setvar: {
    SYNC();
    st = handlers[OP_SETVAR](*this, *f, *I);
    if (st != Status::Ok) goto L_status;
    LOAD();
    NEXT();
}

    // ---- branches ----

L_jz: {
    const Bits v = *--S;
    *S = 0;
    const bool r = truthyBits(v);
    DROP(v);
    BRANCH(r, I);
}
L_jz_w:
    if (!CLEAR1()) goto L_pushw;
    TAKEN(1);
    BRANCH(truthyBits(WORD(I->b)), I + 1);
L_jmpback:
    COUNT_JUMP(I->a);
L_jmp:
    ip = I->a;
    NEXT();
L_jt:
    if (f->condFlag) {
        if (I->a < ip) COUNT_JUMP(I->a);
        ip = I->a;
    }
    NEXT();
L_jf:
    if (!f->condFlag) {
        if (I->a < ip) COUNT_JUMP(I->a);
        ip = I->a;
    }
    NEXT();
L_andor: {
    const Bits v = S[-1];
    if (truthyBits(v) == (I->b != 0)) {
        ip = I->a;
        NEXT();
    }
    *--S = 0;
    DROP(v);
    NEXT();
}
L_andor_w: {
    if (!CLEAR1()) goto L_pushw;
    TAKEN(1);
    const Bits v = WORD(I->b);
    if (truthyBits(v) == (I[1].b != 0)) {
        keep(v);
        *S++ = v;
        ip = I[1].a;
    }
    NEXT();
}

    // ---- tests ----

L_knot: {
    const Bits v = S[-1];
    S[-1] = flagBits(!truthyBits(v));
    DROP(v);
    NEXT();
}
L_isnull: {
    const Bits v = S[-1];
    S[-1] = flagBits(f->condFlag = !v);
    DROP(v);
    NEXT();
}
L_not_t: {
    const Bits v = *--S;
    *S = 0;
    const bool r = !truthyBits(v);
    TAKEN(1);
    DROP(v);
    BRANCH(r, I + 1);
}
L_not_w:
    if (!CLEAR1()) goto L_pushw;
    TAKEN(2);
    BRANCH(!truthyBits(WORD(I->b)), I + 2);
L_isnull_t: {
    const Bits v = *--S;
    *S = 0;
    const bool r = f->condFlag = !v;
    TAKEN(1);
    DROP(v);
    BRANCH(r, I + 1);
}
L_isnull_w: {
    if (!CLEAR1()) goto L_pushw;
    TAKEN(2);
    const bool r = f->condFlag = !WORD(I->b);
    BRANCH(r, I + 2);
}
#define TYPE_TEST(v, k) \
    (!(v) ? false : typeMatches(*this, reinterpret_cast<const Value&>(v), reinterpret_cast<const Value&>(k)))
L_istype_t: {
    if (!CLEAR1()) goto L_pushk;
    const Bits v = *--S, k = I->k();
    *S = 0;
    const bool r = f->condFlag = TYPE_TEST(v, k);
    TAKEN(2);
    DROP(v);
    BRANCH(r, I + 2);
}
L_istype_w: {
    if (!CLEAR2()) goto L_pushw;
    const Bits v = WORD(I->b), k = I[1].k();
    const bool r = f->condFlag = TYPE_TEST(v, k);
    TAKEN(3);
    BRANCH(r, I + 3);
}

L_eqm: {
    const Bits v = *--S;
    *S = 0;
    DROP(v);
    NEXT();
}
L_eqb:
    PUSH(flagBits(f->condFlag));
    NEXT();
// `==` for two values: numbers by what they are, the rest by their bits, but for two lists that may show one thing.
#define SAME(a, b)                                          \
    (isNum(a) && isNum(b)                                   \
         ? numAt(a) == numAt(b)                             \
         : (a) == (b) || (isListBits(a) && isListBits(b) && \
                          sameVars(reinterpret_cast<const Value&>(a), reinterpret_cast<const Value&>(b))))
L_eqa: {
    const Bits a = S[-2], b = S[-1];
    f->condFlag = SAME(a, b);
    S[-2] = b;
    *--S = 0;
    DROP(a);
    NEXT();
}
L_ne: {
    const Bits a = S[-2], b = S[-1];
    f->condFlag = !SAME(a, b);
    S[-2] = flagBits(f->condFlag);
    *--S = 0;
    DROP(a);
    DROP(b);
    NEXT();
}
#define COMPARE(name, cmp)                                     \
    L_##name : {                                               \
        const Bits a = S[-2], b = S[-1];                       \
        if (!isNum(a) || !isNum(b)) goto L_generic;            \
        S[-2] = flagBits(f->condFlag = numAt(a) cmp numAt(b)); \
        --S;                                                   \
        NEXT();                                                \
    }
    COMPARE(lt, <)
    COMPARE(gt, >)
    COMPARE(le, <=)
    COMPARE(ge, >=)

    // ---- two operands ----

// A row of paths, one for each shape. DO(a, b, n, at, pops) has the operands, the instructions to take besides the first,
// the one that does the operation, and how many of the operands are on the stack.
#define ROW(name, DO)                                                                                 \
    L_##name##_tt : DO(S[-2], S[-1], 0, I, 2, L_generic) L_##name##_tk : if (!CLEAR1()) goto L_pushk; \
    DO(S[-1], I->k(), 1, I + 1, 1, L_pushk)                                                           \
    L_##name##_tw : if (!CLEAR1()) goto L_pushw;                                                      \
    DO(S[-1], WORD(I->b), 1, I + 1, 1, L_pushw)                                                       \
    L_##name##_wk : if (!CLEAR2()) goto L_pushw;                                                      \
    DO(WORD(I->b), I[1].k(), 2, I + 2, 0, L_pushw)                                                    \
    L_##name##_ww : if (!CLEAR2()) goto L_pushw;                                                      \
    DO(WORD(I->b), WORD(I[1].b), 2, I + 2, 0, L_pushw)

#define ARITHMETIC(a_, b_, n, at, pops, slow, ok, value) \
    {                                                    \
        const Bits a = (a_), b = (b_);                   \
        if (!isNum(a) || !isNum(b)) goto slow;           \
        const float x = numAt(a), y = numAt(b);          \
        float z;                                         \
        if (!(ok)) goto slow;                            \
        S[-(pops)] = numBits(value);                     \
        S += 1 - (pops);                                 \
        if (n) TAKEN(n);                                 \
        NEXT();                                          \
    }
#define DO(a, b, n, at, pops, slow) ARITHMETIC(a, b, n, at, pops, slow, ((void)z, true), x + y)
    ROW(add, DO)
#undef DO
#define DO(a, b, n, at, pops, slow) ARITHMETIC(a, b, n, at, pops, slow, ((void)z, true), x - y)
    ROW(sub, DO)
#undef DO
#define DO(a, b, n, at, pops, slow) ARITHMETIC(a, b, n, at, pops, slow, ((void)z, true), x* y)
    ROW(mul, DO)
#undef DO
#define DO(a, b, n, at, pops, slow) ARITHMETIC(a, b, n, at, pops, slow, ((void)z, y != 0), x / y)
    ROW(div, DO)
#undef DO
#define DO(a, b, n, at, pops, slow) ARITHMETIC(a, b, n, at, pops, slow, modNumbers(x, y, z), z)
    ROW(mod, DO)
#undef DO
#define DO(a, b, n, at, pops, slow)                                                                        \
    ARITHMETIC(a, b, n, at, pops, slow, ((void)z, x >= 0 && x < 16777216.0f && y >= 0 && y < 16777216.0f), \
               static_cast<float>(static_cast<int32_t>(x) & static_cast<int32_t>(y)))
    ROW(band, DO)
#undef DO

// A comparison and the branch on it, `at->a` instructions on.
#define ORDER(a_, b_, n, at, pops, slow, cmp)               \
    {                                                       \
        const Bits a = (a_), b = (b_);                      \
        if (!isNum(a) || !isNum(b)) goto slow;              \
        const bool r = f->condFlag = numAt(a) cmp numAt(b); \
        S -= (pops);                                        \
        TAKEN((n) + 1);                                     \
        BRANCH(r, (at) + 1);                                \
    }
#define DO(a, b, n, at, pops, slow) ORDER(a, b, n, at, pops, slow, <)
    ROW(jlt, DO)
#undef DO
#define DO(a, b, n, at, pops, slow) ORDER(a, b, n, at, pops, slow, >)
    ROW(jgt, DO)
#undef DO
#define DO(a, b, n, at, pops, slow) ORDER(a, b, n, at, pops, slow, <=)
    ROW(jle, DO)
#undef DO
#define DO(a, b, n, at, pops, slow) ORDER(a, b, n, at, pops, slow, >=)
    ROW(jge, DO)
#undef DO
#define EQUALITY(a_, b_, n, at, pops, slow, equal)         \
    {                                                      \
        const Bits a = (a_), b = (b_);                     \
        const bool same = SAME(a, b), r = same == (equal); \
        f->condFlag = r;                                   \
        if (pops) S -= (pops), S[0] = 0;                   \
        if ((pops) == 2) S[1] = 0;                         \
        const uint32_t on = (at)->a;                       \
        const Ins* const J = (at) + on;                    \
        TAKEN((n) + on);                                   \
        if (pops) DROP(a);                                 \
        if ((pops) == 2) DROP(b);                          \
        BRANCH(r, J);                                      \
    }
#define DO(a, b, n, at, pops, slow) EQUALITY(a, b, n, at, pops, slow, false)
    ROW(jne, DO)
#undef DO
#define DO(a, b, n, at, pops, slow) EQUALITY(a, b, n, at, pops, slow, true)
    ROW(jeq, DO)
#undef DO

    // ---- loops ----

L_jmpfor:
    COUNT_JUMP(I->a);
    I = base + I->a;
    ip = static_cast<uint32_t>(I - base);
    TAKEN(1);
L_forrange: {
    const Bits at = S[-2], last = S[-1];
    if (!isNum(at) || !isNum(last)) goto L_generic;
    if (numAt(at) <= numAt(last)) {
        S[-2] = numBits(numAt(at) + 1);
        PUT(WORD(I->c), at);
    } else {
        ip = I->b;
    }
    NEXT();
}
L_nextset: {  // the next element of a `for(x in L)` into its variable
    if (!f->enums || f->enums->empty() || !CLEAR1()) goto L_generic;
    Enum& e = f->enums->back();
    if (e.liveWorld || e.pos >= e.items.size()) goto L_generic;
    const Bits v = e.items[e.pos].bits();
    if (isThing(v) && thingAt(v)->deleted()) goto L_generic;
    ++e.pos;
    f->condFlag = true;
    keep(v);
    TAKEN(2);
    PUT(WORD(I[1].b), v);
    NEXT();
}

// ---- a variable and a number ----

// x op y for a compound assignment; false where the handler has more to say.
#define COMPOUND(op, x, y, out)                  \
    ((op) == OP_ADDA ? ((out) = (x) + (y), true) \
     : (op) == 0x46  ? ((out) = (x) - (y), true) \
     : (op) == 0x47  ? ((out) = (x) * (y), true) \
     : (y) != 0      ? ((out) = (x) / (y), true) \
                     : false)
#define COMPOUND_WORD(at, rhs, n, pops, slow)                           \
    {                                                                   \
        const Bits a = WORD((at)->b), b = (rhs);                        \
        float z;                                                        \
        if (!isNum(a) || !isNum(b) || !f->argsList.isNull()) goto slow; \
        if (!COMPOUND((at)->op, numAt(a), numAt(b), z)) goto slow;      \
        WORD((at)->b) = numBits(z);                                     \
        S -= (pops);                                                    \
        if (n) TAKEN(n);                                                \
        NEXT();                                                         \
    }
L_compw:
    COMPOUND_WORD(I, S[-1], 0, 1, L_generic)
L_compw_k:
    if (!CLEAR1()) goto L_pushk;
    COMPOUND_WORD(I + 1, I->k(), 1, 0, L_pushk)
L_compw_w:
    if (!CLEAR1()) goto L_pushw;
    COMPOUND_WORD(I + 1, WORD(I->b), 1, 0, L_pushw)
L_incw: {
    const Bits a = WORD(I->b);
    if (!isNum(a) || !f->argsList.isNull()) goto L_generic;
    WORD(I->b) = numBits(numAt(a) + std::bit_cast<float>(I->c));
    NEXT();
}
// The var of a thing in place: `recv` is borrowed from where the frame holds it.
#define COMPOUND_FIELD(recv_, reg, pops, value)                       \
    {                                                                 \
        const Bits recv = (recv_);                                    \
        const VRNode& n = f->code->vr[I->a];                          \
        if (!isThing(recv) || !(n.traits & NT_WRITE)) goto L_generic; \
        const Value* v = siteValue(*this, thingAt(recv), n);          \
        if (!v || !v->isNumber()) goto L_generic;                     \
        const float x = v->num();                                     \
        float z;                                                      \
        if (!(value)) goto L_generic;                                 \
        reg;                                                          \
        S -= (pops);                                                  \
        SYNC();                                                       \
        thingAt(recv)->set(n.cacheSlot, Value::number(z));            \
        NEXT();                                                       \
    }
#define ONE_MORE (z = x + std::bit_cast<float>(I->c), true)
#define OPERAND (isNum(S[-1]) && COMPOUND(I->op, x, numAt(S[-1]), z))
#define BARE (f->cached.isNull() ? f->src.bits() : f->cached.bits())
L_compf:
    COMPOUND_FIELD(WORD(I->b), TO_REGISTER(recv, L_generic), 1, OPERAND)
L_compbf:
    COMPOUND_FIELD(BARE, (void)0, 1, OPERAND)
L_incf:
    COMPOUND_FIELD(WORD(I->b), TO_REGISTER(recv, L_generic), 0, ONE_MORE)
L_incbf:
    COMPOUND_FIELD(BARE, (void)0, 0, ONE_MORE)

    // ---- list elements by position ----

#define ELEMENT(l, i, slow)                                                        \
    if (!isListBits(l) || !isNum(i)) goto slow;                                    \
    const List* const list = static_cast<const List*>(objectAt(l));                \
    const float at = numAt(i);                                                     \
    if (list->role() != List::kPlain || !(at >= 1 && at < 16777216.0f)) goto slow; \
    const uint32_t pos = static_cast<uint32_t>(at) - 1;                            \
    if (pos >= list->size()) goto slow;                                            \
    const Bits v = list->at(pos).bits();                                           \
    keep(v);
L_lget: {
    const Bits l = S[-2];
    ELEMENT(l, S[-1], L_generic)
    S[-2] = v;
    --S;
    DROP(l);
    NEXT();
}
L_lget_ww: {
    if (!CLEAR2()) goto L_pushw;
    const Bits l = WORD(I->b);
    ELEMENT(l, WORD(I[1].b), L_pushw)
    *S++ = v;
    TAKEN(2);
    NEXT();
}

    // ---- calls ----

    {
        ProcInfo* p;
        const Code* c;
        uint32_t argc;
        Bits recv;  // what src becomes
        const Bits* args;
        bool pops;

// Whether the proc starts right here: its code is there, and neither `waitfor = 0` nor the depth asks for more.
#define STARTS(p) \
    ((c = (p)->code.get()) && (p)->waitfor && c->ins.size() >= 2 && f->depth + 1 < static_cast<uint32_t>(maxDepth))

    L_call:
        p = prog.procs[I->a].get();
        if (!STARTS(p)) goto L_generic;
        argc = I->b;
        recv = 0;
        goto L_operands;
    L_super:
        p = prog.parentProc(f->proc);
        if (!p || (f->flags & FF_BYNAME) || !STARTS(p)) goto L_generic;
        recv = f->src.bits();
        keep(recv);
        argc = I->a;
        if (I->op == OP_SUPERARGS) goto L_operands;
        args = reinterpret_cast<const Bits*>(f->slots() + f->proc->nlocals);
        argc = std::min(f->argc, f->nslots - f->proc->nlocals);
        pops = false;
        goto L_enter;
    L_mcall: {
        const VRNode& rn = f->code->vr[I->a];
        if (rn.kind == VK::BareMember) {
            recv = BARE;
        } else if (const VRNode& at = f->code->vr[static_cast<size_t>(rn.sub)]; at.word) {
            recv = WORD(at.word);
        } else if (at.kind == VK::Global) {
            if (at.idx >= globals.size()) goto L_generic;
            recv = globals[at.idx].bits();
        } else {
            const Bits holder = WORD(f->code->vr[static_cast<size_t>(at.sub)].word);
            if (!isThing(holder)) goto L_generic;
            const Value* v = siteValue(*this, thingAt(holder), at);
            if (!v) goto L_generic;
            recv = v->bits();
        }
        if (!isThing(recv)) goto L_generic;
        const uint32_t type = thingAt(recv)->vmFlags;
        p = rn.cacheProc;
        if (rn.cacheSlot != type || type == 0xffff) {
            p = memberProc(prog, *I, rn, type);
            if (!p) goto L_generic;
        }
        if (!STARTS(p)) goto L_generic;
        argc = I->c;
        if (rn.kind != VK::BareMember) TO_REGISTER(recv, L_generic);
        keep(recv);
    }
    L_operands:
        args = S - argc;
        pops = true;
    L_enter:
        const uint32_t nloc = p->nlocals;
        Frame* const g = newFrame(p, *c, nloc + std::max(p->nargs, argc));
        Bits* const to = reinterpret_cast<Bits*>(g->slots()) + nloc;
        for (uint32_t k = 0; k < argc; ++k) to[k] = args[k];
        if (pops) {
            S -= argc;
            for (uint32_t k = 0; k < argc; ++k) S[k] = 0;
        } else {
            for (uint32_t k = 0; k < argc; ++k) keep(to[k]);
        }
        g->argc = argc;
        g->depth = f->depth + 1;
        g->caller = f;
        g->src = Value::fromBits(recv);
        g->usr = f->usr;
        SYNC();
        t->top = f = g;
        base = c->ins.data();
        S = reinterpret_cast<Bits*>(f->stack);
        ip = 0;
        NEXT();
    }

    {
        Bits rv;  // owned
    L_kret:
        if (!CLEAR1()) goto L_pushk;
        rv = I->k();
        keep(rv);
        TAKEN(1);
        goto L_returned;
    L_ret:
        rv = *--S;
        *S = 0;
    L_returned:
        keep(rv);
        {
            const Bits was = f->dot.releaseBits();
            f->dot = Value::fromBits(rv);
            DROP(was);
        }
        goto L_leave;
    L_end:
        rv = f->dot.bits();
        keep(rv);
    L_leave:
        SYNC();
        if (f->flags & FF_NEWOBJ) {
            const Bits was = rv;
            rv = f->retOverride.bits();
            keep(rv);
            DROP(was);
        }
        Frame* const c = f->caller;
        t->top = c;
        PC_CALL();
        freeFrame(f);
        ++stats.calls;
        if (!c) {
            t->finished = true;
            t->result = Value::fromBits(rv);
            curTask = savedTask;
            return RunResult::Finished;
        }
        c->push(Value::fromBits(rv));
        f = c;
        base = f->code->ins.data();
        LOAD();
        NEXT();
    }

L_generic: {
    SYNC();
    if (base != f->code->ins.data()) [[unlikely]] {  // MOVED(): the proc goes on after the path that let go
        base = f->code->ins.data();
        f->goneIp = ip - 1;
    }
    OpFn fn = I->op < kOpSpace ? handlers[I->op] : nullptr;
    if (!fn) {
        st = I->aux == kNoTarget && f->goneIp && I->op == kOpUnknown ? runGone(*f)
             : I->op != kOpUnknown   ? defect(*f, "unimplemented opcode %#04x", unsigned(I->op))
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
        const bool branched = ins.op == OP_AND || ins.op == OP_OR || ins.op == 0x13d;
        if (st == Status::Ok && !branched && int64_t(at->sp) != before - pops + pushes) {
            std::fprintf(stderr, "opcode %#x left %u operands of %lld\n", unsigned(ins.op), at->sp, (long long)before);
            std::abort();
        }
    }
#else
    st = fn(*this, *f, *I);
#endif
    if (st == Status::Ok) {
        LOAD();
        NEXT();
    }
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
            // The faulting proc dies; its caller resumes with what `.` held (or the object, for a `new`).
            {
                Value rv = ff->flags & FF_NEWOBJ ? ff->retOverride : ff->dot;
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
        case Status::Ok: LOAD(); NEXT();
    }
    curTask = savedTask;
    return RunResult::Finished;
}

}  // namespace within::vm
