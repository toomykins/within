// Control flow beyond plain jumps: the range-form switch.
#include "opcodes.h"
#include "ops.h"

namespace within::vm {

namespace {

// VSWITCH: [nRanges] (lo hi target)*  [nValues] (const target)*  [else]. Ranges first, inclusive, then values.
Status opVSwitch(Interp& in, Frame& f, const Ins& i) {
    Value subj = f.pop();
    const auto& t = f.code->tab;
    size_t p = i.a;
    uint32_t nr = t[p++];
    uint32_t target = 0;
    bool matched = false;
    for (uint32_t e = 0; e < nr; ++e, p += 5) {
        Value lo = constant(uint64_t(t[p]) | uint64_t(t[p + 1]) << 32);
        Value hi = constant(uint64_t(t[p + 2]) | uint64_t(t[p + 3]) << 32);
        if (!matched && numOf(subj) >= numOf(lo) && numOf(subj) <= numOf(hi)) {
            target = t[p + 4];
            matched = true;
        }
    }
    uint32_t nv = t[p++];
    for (uint32_t e = 0; e < nv; ++e, p += 3) {
        Value c = constant(uint64_t(t[p]) | uint64_t(t[p + 1]) << 32);
        bool m = (subj.isString() || c.isString()) ? in.toText(subj) == in.toText(c) : in.equal(subj, c);
        if (!matched && m) {
            target = t[p + 2];
            matched = true;
        }
    }
    if (!matched) target = t[p];
    f.ip = target;
    return Status::Ok;
}

// SCOPE: open a try. b = region end word (the catch), c = region start word.
Status opScope(Interp&, Frame& f, const Ins& i) {
    if (!f.scopes) f.scopes = new std::vector<Scope>();
    f.scopes->push_back(Scope{i.c, i.b, i.a, f.sp, f.enums ? static_cast<uint32_t>(f.enums->size()) : 0});
    return Status::Ok;
}

// BREAK / CONTINUE: pop every open try the target escapes.
Status opScopeJump(Interp&, Frame& f, const Ins& i) {
    while (f.scopes && !f.scopes->empty()) {
        const Scope& s = f.scopes->back();
        uint32_t d = i.b - 1;
        if (d >= s.startW && d < s.catchW) break;
        f.scopes->pop_back();
    }
    f.ip = i.a;
    return Status::Ok;
}

// THROW: the exception goes to the nearest try up the whole chain. Uncaught, it logs one line and the
// throwing proc dies like any fault.
Status opThrow(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (Frame* cf = in.findCatchFrame(in.curTask)) {
        in.deliverCatch(in.curTask, cf, std::move(v));
        return Status::Call;  // the top frame changed: reload
    }
    in.faultThrown = true;
    in.faultThrownValue = v;
    std::string msg;
    if (v.isHeap() && !v.isString() && !v.isList()) {
        const DmString* nameS = in.heap.strings().find("name");
        Value nv;
        if (nameS) in.getField(f, v, nameS, nv);
        if (nv.isString()) msg = std::string(nv.str()->view());
    }
    return in.raiseText(f, msg);
}

// PICK: [count] (threshold target)* [default]; one draw over 0x10000.
Status opPick(Interp& in, Frame& f, const Ins& i) {
    const auto& t = f.code->tab;
    uint32_t count = t[i.a];
    uint32_t target = t[i.a + 1];
    float fl = in.randomFloat().num();
    uint32_t r = static_cast<uint32_t>(static_cast<float>(double(fl) * 65536.0f));
    for (uint32_t e = 0; e < count; ++e)
        if (r < t[i.a + 2 + 2 * e]) {
            target = t[i.a + 3 + 2 * e];
            break;
        }
    f.ip = target;
    return Status::Ok;
}

// PICKPROB: runtime weights on the stack, one RandDouble draw (word / 2^32, all 32 bits).
Status opPickProb(Interp& in, Frame& f, const Ins& i) {
    const auto& t = f.code->tab;
    uint32_t n = t[i.a];
    std::vector<double> w(n);
    for (uint32_t k = n; k-- > 0;) w[k] = double(numOf(f.pop()));
    double sum = 0;
    for (double x : w) sum += x;
    double d = double(in.randomWord()) * 2.3283064365386963e-10;
    if (sum == 0) return in.raise(f, "At least one element must have non-zero probability");
    uint32_t target = t[i.a + n];
    double cum = 0;
    for (uint32_t k = 0; k < n; ++k) {
        cum += w[k];
        if (d < cum / sum) {
            target = t[i.a + 1 + k];
            break;
        }
    }
    f.ip = target;
    return Status::Ok;
}

// `a?.b`: a null receiver jumps over the access and stays as the result; otherwise the receiver is popped into the
// receiver register for the access that follows. `a?.b = v` has no result and takes the null along.
template <bool Stays>
Status opNullCond(Interp&, Frame& f, const Ins& i) {
    if (f.top().isNull()) {
        if (!Stays) --f.sp;
        f.ip = i.a;
        return Status::Ok;
    }
    f.cached = f.pop();
    return Status::Ok;
}

// A compound assignment (`d ||= o::k`, `o?.v += t`) is bracketed so that what its right side does to the cached
// receiver register is undone before the store, which then names the bare field of the same receiver again.
template <Value Frame::* Reg>
Status opRegSave(Interp&, Frame& f, const Ins&) {
    if (!f.regSaves) f.regSaves = new std::vector<Value>();
    f.regSaves->push_back(f.*Reg);
    return Status::Ok;
}

template <Value Frame::* Reg>
Status opRegRestore(Interp& in, Frame& f, const Ins&) {
    if (!f.regSaves || f.regSaves->empty()) return in.defect(f, "register restore with no matching save");
    f.*Reg = std::move(f.regSaves->back());
    f.regSaves->pop_back();
    return Status::Ok;
}

}  // namespace

void registerFlowOps() {
    reg(0x13d, opNullCond<true>, "NULLCOND");
    reg(0x13e, opNullCond<false>, "NULLCONDASSIGN");
    reg(0x142, opRegSave<&Frame::cached>, "REG_SAVE");
    reg(0x143, opRegRestore<&Frame::cached>, "REG_RESTORE");
    reg(0x15b, opRegSave<&Frame::elemIdx>, "INDEX_SAVE");
    reg(0x15c, opRegRestore<&Frame::elemIdx>, "INDEX_RESTORE");
    reg(0x7a, opVSwitch, "VSWITCH");
    reg(0x12c, opScope, "SCOPE");
    reg(0x12d, opThrow, "THROW");
    reg(0x12e, opScopeJump, "BREAK");
    reg(0x12f, opScopeJump, "CONTINUE");
    reg(0x79, opPick, "PICK");
    reg(0xb1, opPickProb, "PICKPROB");
}

}  // namespace within::vm
