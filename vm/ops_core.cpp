// Core opcodes: pushes and stores, arithmetic and comparison, control flow, switch and for-range.
// Each handler is registered by opcode; the run loop inlines the hottest and falls back here.
#include <cmath>

#include "opcodes.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

void reg(uint16_t op, OpFn fn, const char* name) { Interp::registerOp(op, fn, name); }

namespace {

Status inlineOnly(Interp& in, Frame& f, const Ins&) { return in.defect(f, "inline opcode reached out of line"); }

Status opPush(Interp&, Frame& f, const Ins& i) {
    f.push(constant(i.k()));
    return Status::Ok;
}

Status opPushVar(Interp& in, Frame& f, const Ins& i) {
    Value v;
    Status s = in.loadRef(f, *f.code, static_cast<int32_t>(i.a), v);
    if (s != Status::Ok) return s;
    f.push(std::move(v));
    return Status::Ok;
}

Status opSetVar(Interp& in, Frame& f, const Ins& i) {
    bool local = f.code->vr[i.a].kind == VK::Local;
    return in.storeRef(f, *f.code, static_cast<int32_t>(i.a), local ? f.pop() : f.popStale());
}

Status opSetVarKeep(Interp& in, Frame& f, const Ins& i) {
    Value v = f.pop();
    Status s = in.storeRef(f, *f.code, static_cast<int32_t>(i.a), v);
    if (s != Status::Ok) return s;
    f.push(std::move(v));
    return Status::Ok;
}

// ++x x++ --x x-- and the statement forms. The post form yields the original value verbatim, whatever its kind; a
// non-number counts as 0.
template <int Delta, bool Push, bool PushNew>
Status opIncDec(Interp& in, Frame& f, const Ins& i) {
    Value cur;
    Place at;
    Status s = readPlace(in, f, static_cast<int32_t>(i.a), at, cur);
    if (s != Status::Ok) return s;
    Value nv;
    if (ProcInfo* p = !cur.isHeap() ? nullptr : in.userOperator(cur, Delta > 0 ? "operator++" : "operator--")) {
        // `x++` as a value passes 1, the other forms nothing; a statement leaves the variable as it was.
        std::vector<Value> args;
        if (Push && !PushNew) args.push_back(Value::number(1));
        nv = in.callFromNative(p, cur, std::move(args));
        if (!Push) return Status::Ok;
    } else {
        nv = Value::number(numOf(cur) + float(Delta));
    }
    s = writePlace(in, f, at, nv);
    if (s != Status::Ok) return s;
    if (Push) f.push(PushNew ? nv : cur);
    return Status::Ok;
}

// a op b for two numbers, as arith() works it out; false where that is left to it.
template <ArithKind K>
bool numberOp(float a, float b, float& out) {
    if constexpr (K == AK_ADD) {
        out = a + b;
    } else if constexpr (K == AK_SUB) {
        out = a - b;
    } else if constexpr (K == AK_MUL) {
        out = a * b;
    } else if constexpr (K == AK_DIV) {
        if (b == 0) return false;
        out = a / b;
    } else if constexpr (K == AK_AND) {
        out = static_cast<float>(mask24(a) & mask24(b));
    } else if constexpr (K == AK_OR) {
        out = static_cast<float>(mask24(a) | mask24(b));
    } else if constexpr (K == AK_XOR) {
        out = static_cast<float>(mask24(a) ^ mask24(b));
    } else {
        return false;
    }
    return true;
}

template <ArithKind K>
Status opBinary(Interp& in, Frame& f, const Ins&) {
    {
        Value &r = f.stack[f.sp - 1], &l = f.stack[f.sp - 2];
        if (float x; l.isNumber() && r.isNumber() && numberOp<K>(l.num(), r.num(), x)) {
            l = Value::number(x);
            --f.sp;
            return Status::Ok;
        }
    }
    Value b = f.pop();
    Value a = f.pop();
    if (a.isList() && (K == AK_ADD || K == AK_SUB || K == AK_OR || K == AK_AND || K == AK_XOR)) {
        Value out;
        Status s = listBinary(in, f,
                              K == AK_ADD   ? OP_ADD
                              : K == AK_SUB ? OP_SUB
                              : K == AK_OR  ? OP_BOR
                              : K == AK_AND ? OP_BAND
                                            : OP_BXOR,
                              a, b, out);
        if (s != Status::Ok) return s;
        f.push(std::move(out));
        return Status::Ok;
    }
    Value out;
    Status s = arith(in, f, K, a, b, false, out);
    if (s != Status::Ok) return s;
    f.push(std::move(out));
    return Status::Ok;
}

template <ArithKind K>
Status opCompound(Interp& in, Frame& f, const Ins& i) {
    Value rhs = f.pop();
    Value cur;
    Status s;
    if constexpr (K == AK_ADD) {
        // area.contents += x is area.contents.Add(x): the area's list is not composed to be added to
        const VRNode& n = f.code->vr[i.a];
        if (n.kind == VK::Field && n.name == in.prog.nm.contents && n.sub >= 0) {
            VK bk = f.code->vr[static_cast<size_t>(n.sub)].kind;
            if (bk == VK::Local || bk == VK::Arg || bk == VK::Src || bk == VK::Global) {
                Value base;
                s = in.loadRef(f, *f.code, n.sub, base);
                if (s != Status::Ok) return s;
                if (Atom* area = in.atomOf(base); area && area->tag() == Tag::Area) {
                    std::vector<Value> items;
                    if (rhs.isList())
                        items.assign(rhs.list()->begin(), rhs.list()->end());
                    else
                        items.push_back(rhs);
                    if (s = contentsAdd(in, f, area, items); s != Status::Ok) return s;
                    f.cached = std::move(base);
                    return Status::Ok;
                }
            }
        }
    }
    Place at;
    s = readPlace(in, f, static_cast<int32_t>(i.a), at, cur);
    if (s != Status::Ok) return s;
    if (float x; cur.isNumber() && rhs.isNumber() && numberOp<K>(cur.num(), rhs.num(), x))
        return writePlace(in, f, at, Value::number(x));
    Value out;
    if (cur.isList() && (K == AK_ADD || K == AK_SUB || K == AK_OR || K == AK_AND || K == AK_XOR)) {
        s = listCompound(in, f, i.op, cur, rhs);
        if (s != Status::Ok) return s;
        out = cur;
    } else {
        s = arith(in, f, K, cur, rhs, true, out);
        if (s != Status::Ok) return s;
        // An object's own operator has answered: `a <<= b` leaves `a` as it is.
        if ((K == AK_SHL || K == AK_SHR) && cur.isHeap()) return Status::Ok;
    }
    return writePlace(in, f, at, std::move(out));
}

Status opIsPointer(Interp& in, Frame& f, const Ins&) {
    const Value v = f.pop();
    f.condFlag = v.isHeap() && !v.isString() && !v.isList() && in.typeOf(v) == in.prog.ptrType;
    f.push(boolv(f.condFlag));
    return Status::Ok;
}

// `a := b`: a datum's own operator:= says what the variable becomes; a pixloc or a vector is made anew from b.
Status opAssignInto(Interp& in, Frame& f, const Ins& i) {
    Value rhs = f.pop(), cur, out;
    Place at;
    Status s = readPlace(in, f, static_cast<int32_t>(i.a), at, cur);
    if (s != Status::Ok) return s;
    if (ProcInfo* p = in.userOperator(cur, "operator:=")) {
        out = in.callFromNative(p, cur, {std::move(rhs)});
    } else if (isPixloc(in, cur) || isVector(in, cur)) {
        s = isPixloc(in, cur) ? pixlocConstruct(in, f, {rhs}, out) : vectorConstruct(in, f, {rhs}, out);
        if (s != Status::Ok) return s;
    } else {
        out = std::move(rhs);
    }
    return writePlace(in, f, at, std::move(out));
}

Status opNeg(Interp& in, Frame& f, const Ins&) {
    Value a = f.pop();
    if (isVector(in, a)) {
        f.push(vectorNeg(in, a));
        return Status::Ok;
    }
    if (Value out; generatorNeg(in, a, out)) {
        f.push(std::move(out));
        return Status::Ok;
    }
    // Unary minus on a datum calls the same operator- as the binary one, with no argument.
    if (ProcInfo* p = in.userOperator(a, "operator-")) {
        f.push(in.callFromNative(p, a, {}));
        return Status::Ok;
    }
    f.push(Value::number(-numOf(a)));
    return Status::Ok;
}
Status opNot(Interp&, Frame& f, const Ins&) {
    Value a = f.pop();
    f.push(boolv(!truthy(a)));
    return Status::Ok;
}
Status opBnot(Interp& in, Frame& f, const Ins&) {
    Value a = f.pop();
    Status st = Status::Ok;
    if (Value inv; a.isHeap() && matrixInverse(in, f, a, inv, st)) {
        if (st == Status::Ok) f.push(std::move(inv));
        return st;
    }
    if (ProcInfo* p = in.userOperator(a, "operator~")) {
        f.push(in.callFromNative(p, a, {}));
        return Status::Ok;
    }
    f.push(Value::number(static_cast<float>((~mask24(numOf(a))) & 0xffffff)));
    return Status::Ok;
}

Status opNe(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop();
    Value a = f.pop();
    bool r = !in.equal(a, b);
    f.condFlag = r;
    f.push(boolv(r));
    return Status::Ok;
}
Status opEqA(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop();
    Value a = f.pop();
    f.condFlag = in.equal(a, b);
    f.push(std::move(b));
    return Status::Ok;
}
Status opEqM(Interp&, Frame& f, const Ins&) {
    f.pop();
    return Status::Ok;
}
Status opEqB(Interp&, Frame& f, const Ins&) {
    f.push(boolv(f.condFlag));
    return Status::Ok;
}
Status opRel(Interp& in, Frame& f, const Ins& i) {
    Value b = f.pop();
    Value a = f.pop();
    Value out;
    Status s = relational(in, f, i.op, a, b, out);
    if (s != Status::Ok) return s;
    f.condFlag = truthy(out);
    f.push(std::move(out));
    return Status::Ok;
}

Status opJz(Interp&, Frame& f, const Ins& i) {
    bool tr = truthy(f.pop());
    bool ifTrue = i.aux == 0x0010 || i.aux == 0x00f9;
    if (tr == ifTrue) f.ip = i.a;
    return Status::Ok;
}
Status opJmp(Interp&, Frame& f, const Ins& i) {
    f.ip = i.a;
    return Status::Ok;
}
Status opJt(Interp&, Frame& f, const Ins& i) {
    if (f.condFlag) f.ip = i.a;
    return Status::Ok;
}
Status opJf(Interp&, Frame& f, const Ins& i) {
    if (!f.condFlag) f.ip = i.a;
    return Status::Ok;
}
// && : a falsy left operand stays as the result and jumps; a truthy one is dropped.
Status opAnd(Interp&, Frame& f, const Ins& i) {
    if (!truthy(f.top())) {
        f.ip = i.a;
        return Status::Ok;
    }
    f.pop();
    return Status::Ok;
}
Status opOr(Interp&, Frame& f, const Ins& i) {
    if (truthy(f.top())) {
        f.ip = i.a;
        return Status::Ok;
    }
    f.pop();
    return Status::Ok;
}

Status opPopN(Interp&, Frame& f, const Ins& i) {
    for (uint32_t n = i.a; n && f.sp; --n) f.pop();
    return Status::Ok;
}
Status opDup(Interp&, Frame& f, const Ins&) {
    Value v = f.top();
    f.push(std::move(v));
    return Status::Ok;
}
Status opNop(Interp&, Frame&, const Ins&) { return Status::Ok; }

// refcount(x): the operand is itself a stack reference, so it reads one less than the raw count.
Status opRefCount(Interp&, Frame& f, const Ins&) {
    Value v = f.pop();
    const bool view =
        v.isList() && v.list()->fixedView() && !(v.list()->role() == List::kVars && v.list()->viewOwner().isHeap());
    f.push(Value::number(view ? 0.0f : static_cast<float>(dmRefcount(v))));
    return Status::Ok;
}

// SWCASE, which cmptext() is made of: equal in any case, \proper and \improper aside, and anything but text counts as "".
Status opSwCase(Interp&, Frame& f, const Ins&) {
    const Value cand = f.pop();
    const Value& subj = f.top();
    if (cand.isString() && subj.isString() && cand.str() == subj.str()) {
        f.condFlag = true;
        return Status::Ok;
    }
    const auto text = [](const Value& v) { return v.isString() ? stripNameMacros(v.str()->view()) : std::string(); };
    f.condFlag = sameFold(text(subj), text(cand));
    return Status::Ok;
}

Status opSwitch(Interp& in, Frame& f, const Ins& i) {
    Value subj = f.pop();
    const auto& t = f.code->tab;
    uint32_t count = t[i.a], target = t[i.a + 1];
    for (uint32_t e = 0; e < count; ++e) {
        uint64_t kb = uint64_t(t[i.a + 2 + e * 3]) | uint64_t(t[i.a + 3 + e * 3]) << 32;
        Value c = constant(kb);
        bool match = (subj.isString() || c.isString()) ? in.toText(subj) == in.toText(c) : in.equal(subj, c);
        if (match) {
            target = t[i.a + 4 + e * 3];
            break;
        }
    }
    f.ip = target;
    return Status::Ok;
}

// for(i = lo to hi step s): the bounds stay on the stack, the counter in the place of lo. It holds what the next iteration
// stores in the loop variable. Whatever is not a number is refused before the first test.
Status opForSetup(Interp& in, Frame& f, const Ins&) {
    if (!f.stack[f.sp - 2].isNumber() || !f.stack[f.sp - 1].isNumber()) return in.raise(f, "bad number");
    return Status::Ok;
}
Status opForStepSetup(Interp& in, Frame& f, const Ins&) {
    for (uint32_t k = 3; k > 0; --k)
        if (!f.stack[f.sp - k].isNumber()) return in.raise(f, "bad number");
    return Status::Ok;
}
// What the test reads. The setup has refused everything but numbers, so another kind is here only when the body left an
// operand above the bounds, which no compiler makes it do. The low 24 bits of its \ref then count as the bits of a
// float: 0, or next to 0.
float loopNumber(const Value& v) {
    if (v.isNumber()) [[likely]]
        return v.num();
    return std::bit_cast<float>(refWord(v) & 0xffffff);
}
Status opForRange(Interp& in, Frame& f, const Ins& i) {
    Value& ctr = f.stack[f.sp - 2];
    const float at = loopNumber(ctr);
    if (!(at <= loopNumber(f.stack[f.sp - 1]))) {
        f.ip = i.b;
        return Status::Ok;
    }
    return in.storeRef(f, *f.code, static_cast<int32_t>(i.a), std::exchange(ctr, Value::number(at + 1)));
}
// A step of 0 counts down, so it never ends when it starts at or above the bound.
Status opForStep(Interp& in, Frame& f, const Ins& i) {
    const float step = loopNumber(f.stack[f.sp - 1]);
    const float hi = loopNumber(f.stack[f.sp - 2]);
    Value& ctr = f.stack[f.sp - 3];
    const float at = loopNumber(ctr);
    if (!(step > 0 ? at <= hi : at >= hi)) {
        f.ip = i.b;
        return Status::Ok;
    }
    return in.storeRef(f, *f.code, static_cast<int32_t>(i.a), std::exchange(ctr, Value::number(at + step)));
}

// Pushes what the preceding compound assign wrote: re-reads its target.
Status opAssignResult(Interp& in, Frame& f, const Ins&) {
    if (f.ip < 2) return in.defect(f, "assign-result with no preceding instruction");
    const Ins& prev = f.code->ins[f.ip - 2];
    if ((prev.op < OP_ADDA || prev.op > OP_SHRA) && prev.op != 0x15a && prev.op != 0x177)
        return in.defect(f, "assign-result follows %#04x", unsigned(prev.op));
    Value v;
    Status s = in.loadRef(f, *f.code, static_cast<int32_t>(prev.a), v);
    if (s != Status::Ok) return s;
    f.push(std::move(v));
    return Status::Ok;
}

Status opIsNull(Interp&, Frame& f, const Ins&) {
    Value v = f.pop();
    bool r = v.isNull();
    f.condFlag = r;
    f.push(boolv(r));
    return Status::Ok;
}

}  // namespace

void registerCoreOps() {
    reg(0x178, opRefCount, "REFCOUNT");
    reg(OP_END, inlineOnly, "END");
    reg(OP_RET, inlineOnly, "RET");
    reg(OP_PUSHI16, opPush, "PUSHI16");
    reg(OP_PUSHK, opPush, "PUSHK");
    reg(OP_PUSHVAR, opPushVar, "PUSHVAR");
    reg(OP_SETVAR, opSetVar, "SETVAR");
    reg(OP_SETVARKEEP, opSetVarKeep, "SETVARK");
    reg(OP_PREINC, opIncDec<1, true, true>, "PREINC");
    reg(OP_POSTINC, opIncDec<1, true, false>, "POSTINC");
    reg(OP_PREDEC, opIncDec<-1, true, true>, "PREDEC");
    reg(OP_POSTDEC, opIncDec<-1, true, false>, "POSTDEC");
    reg(OP_INC, opIncDec<1, false, false>, "INC");
    reg(OP_DEC, opIncDec<-1, false, false>, "DEC");
    reg(OP_ADD, opBinary<AK_ADD>, "ADD");
    reg(OP_SUB, opBinary<AK_SUB>, "SUB");
    reg(OP_MUL, opBinary<AK_MUL>, "MUL");
    reg(OP_DIV, opBinary<AK_DIV>, "DIV");
    reg(OP_MOD, opBinary<AK_MOD>, "MOD");
    reg(OP_POW, opBinary<AK_POW>, "POW");
    reg(OP_BAND, opBinary<AK_AND>, "BAND");
    reg(OP_BOR, opBinary<AK_OR>, "BOR");
    reg(OP_BXOR, opBinary<AK_XOR>, "BXOR");
    reg(OP_SHL, opBinary<AK_SHL>, "SHL");
    reg(OP_SHR, opBinary<AK_SHR>, "SHR");
    reg(OP_ADDA, opCompound<AK_ADD>, "ADDA");
    reg(0x46, opCompound<AK_SUB>, "SUBA");
    reg(0x47, opCompound<AK_MUL>, "MULA");
    reg(0x48, opCompound<AK_DIV>, "DIVA");
    reg(0x49, opCompound<AK_MOD>, "MODA");
    reg(0x4a, opCompound<AK_AND>, "ANDA");
    reg(0x4b, opCompound<AK_OR>, "ORA");
    reg(OP_XORA, opCompound<AK_XOR>, "XORA");
    reg(0x4d, opCompound<AK_SHL>, "SHLA");
    reg(OP_SHRA, opCompound<AK_SHR>, "SHRA");
    reg(0x15a, opAssignInto, "ASSIGNINTO");
    reg(0x166, opIsPointer, "ISPOINTER");
    reg(OP_NEG, opNeg, "NEG");
    reg(OP_NOT, opNot, "NOT");
    reg(OP_BNOT, opBnot, "BNOT");
    reg(OP_NE, opNe, "NE");
    reg(OP_EQA, opEqA, "EQ.a");
    reg(OP_EQM, opEqM, "EQ.m");
    reg(OP_EQB, opEqB, "EQ.b");
    reg(OP_LT, opRel, "LT");
    reg(OP_GT, opRel, "GT");
    reg(OP_LE, opRel, "LE");
    reg(OP_GE, opRel, "GE");
    reg(OP_JZ, opJz, "JZ");
    reg(OP_JMP, opJmp, "JMP");
    reg(OP_JMPLOOP, opJmp, "JMPLOOP");
    reg(OP_JT, opJt, "JT");
    reg(OP_JF, opJf, "JF");
    reg(OP_JTL, opJt, "JTL");
    reg(OP_JFL, opJf, "JFL");
    reg(OP_AND, opAnd, "AND");
    reg(OP_OR, opOr, "OR");
    reg(OP_POPN, opPopN, "POPN");
    reg(0x13c, opDup, "DUP");
    reg(OP_DBGFILE, opNop, "DBGFILE");
    reg(OP_DBGLINE, opNop, "DBGLINE");
    reg(OP_STMTMARK, opNop, "STMTMARK");
    reg(OP_SWCASE, opSwCase, "SWCASE");
    reg(OP_SWITCH, opSwitch, "SWITCH");
    reg(OP_FORSETUP, opForSetup, "FORSETUP");
    reg(OP_FORRANGE, opForRange, "FORRANGE");
    reg(OP_FORSTEPSETUP, opForStepSetup, "FORSTEPSETUP");
    reg(OP_FORSTEP, opForStep, "FORSTEP");
    reg(0x13f, opAssignResult, "ASSIGNRESULT");
    reg(OP_ISNULL, opIsNull, "ISNULL");
}

}  // namespace within::vm
