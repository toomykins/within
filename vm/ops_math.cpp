// Numeric builtins and the random family.
#include <algorithm>
#include <bit>
#include <cmath>

#include "opcodes.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

namespace {

constexpr double kPi = 3.14159265358979323846;

Status minMaxPair(Interp& in, Frame& f, const Value& a, const Value& b, bool mx, Value& out);

double dFract(double x) { return x - std::trunc(x); }

// A vector or a pixloc rounds component by component; to the angle functions it is 0.
template <double (*F)(double), bool Parts = false>
Status opMath1(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (Value out; Parts && v.isHeap() && (vectorMap(in, v, F, out) || pixlocMap(in, v, F, F == dFract, out))) {
        f.push(std::move(out));
        return Status::Ok;
    }
    f.push(Value::number(static_cast<float>(F(double(numOf(v))))));
    return Status::Ok;
}
double dAbs(double x) { return std::fabs(x); }
double dFloor(double x) { return std::floor(x); }
double dCeil(double x) { return std::ceil(x); }
double dTrunc(double x) { return std::trunc(x); }
// Exact at every quarter turn, where the library's value is only close to zero.
double dSin(double x) {
    const double r = std::fmod(x, 360.0);
    return std::fmod(r, 180.0) == 0 ? 0.0 : std::sin(r * kPi / 180.0);
}
double dCos(double x) {
    const double r = std::fmod(x, 360.0);
    return std::fabs(std::fmod(r, 180.0)) == 90 ? 0.0 : std::cos(r * kPi / 180.0);
}
// `#pragma math fast`: whatever the library gives.
double fastSin(double x) { return std::sin(x * (kPi / 180.0)); }
double fastCos(double x) { return std::cos(x * (kPi / 180.0)); }
double fastTan(double x) { return std::tan(x * (kPi / 180.0)); }
double dSign(double x) { return x > 0 ? 1 : x < 0 ? -1 : 0; }

Status opSqrt(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (numOf(v) < 0) return in.raise(f, "illegal: sqrt(%f)", double(numOf(v)));
    f.push(Value::number(static_cast<float>(std::sqrt(double(numOf(v))))));
    return Status::Ok;
}

// round(a, b): floor(a / b + 0.5) * b; a zero step is a division by zero.
Status opRound2(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    Status st = Status::Ok;
    if (Value out; a.isHeap() && vectorRound(in, f, a, b, out, st)) {
        f.push(std::move(out));
        return st;
    }
    if (numOf(b) == 0) return in.raise(f, "Division by zero");
    double r = std::floor(double(numOf(a)) / double(numOf(b)) + 0.5) * double(numOf(b));
    f.push(Value::number(static_cast<float>(r)));
    return Status::Ok;
}

Status opProb(Interp& in, Frame& f, const Ins&) {
    Value p = f.pop();
    float draw = in.randomFloat().num();
    f.push(boolv(double(numOf(p)) > double(draw) * 100));
    return Status::Ok;
}

int64_t intn(Interp& in, int64_t n) {
    if (n <= 0) return 0;
    float fl = in.randomFloat().num();
    return static_cast<int64_t>(static_cast<float>(double(fl) * double(static_cast<float>(n))));
}

Status opRand1(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (v.isNull()) {
        f.push(in.randomFloat());
        return Status::Ok;
    }
    int64_t n = toI32(numOf(v));
    f.push(Value::number(n < 1 ? 0.0f : static_cast<float>(intn(in, n + 1))));
    return Status::Ok;
}
Status opRand2(Interp& in, Frame& f, const Ins&) {
    Value hi = f.pop(), lo = f.pop();
    int64_t l = toI32(numOf(lo)), h = toI32(numOf(hi));
    if (l > h) std::swap(l, h);
    f.push(Value::number(static_cast<float>(l + intn(in, h - l + 1))));
    return Status::Ok;
}

Status minMaxPair(Interp& in, Frame& f, const Value& a, const Value& b, bool mx, Value& out) {
    bool an = a.isNull(), bn = b.isNull();
    if (an && bn) {
        out = Value();
        return Status::Ok;
    }
    if ((an && b.isNumber()) || (a.isNumber() && bn)) {
        const Value& n = an ? b : a;
        const Value& nl = an ? a : b;
        out = ((mx && n.num() >= 0) || (!mx && n.num() <= 0)) ? n : nl;
        return Status::Ok;
    }
    if (an && isVector(in, b)) {
        out = Value();
        return Status::Ok;
    }
    if (an && !b.isString())
        return in.raiseText(f, "type mismatch: cannot compare " + in.dmOperand(b) + " to " + in.dmOperand(a));
    if (an || bn) {
        if (mx)
            out = b;
        else
            out = an ? a : b;
        return Status::Ok;
    }
    if (a.isNumber() && b.isNumber()) {
        out = ((mx && a.num() > b.num()) || (!mx && a.num() < b.num())) ? a : b;
        return Status::Ok;
    }
    if (a.isString() && b.isString()) {
        int c = a.str()->view().compare(b.str()->view());
        out = ((mx && c > 0) || (!mx && c < 0)) ? a : b;
        return Status::Ok;
    }
    if (vectorPick(in, a, b, mx, out)) return Status::Ok;
    return in.raiseText(f, "type mismatch: cannot compare " + in.dmOperand(b) + " to " + in.dmOperand(a));
}

template <bool Max>
Status opMinMax(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    if (n < 1) return in.defect(f, "MIN/MAX with no operands");
    std::vector<Value> a(n);
    for (uint32_t k = n; k-- > 0;) a[k] = f.pop();
    Value acc = a[n - 1];
    for (uint32_t k = n - 1; k-- > 0;) {
        Value r;
        Status s = minMaxPair(in, f, a[k], acc, Max, r);
        if (s != Status::Ok) return s;
        acc = std::move(r);
    }
    f.push(std::move(acc));
    return Status::Ok;
}

Status opSign(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (Value out; v.isHeap() && vectorMap(in, v, dSign, out)) {
        f.push(std::move(out));
        return Status::Ok;
    }
    f.push(Value::number(v.isNumber() ? static_cast<float>(dSign(v.num())) : 0.0f));
    return Status::Ok;
}

Status opIsNaN(Interp&, Frame& f, const Ins&) {
    Value v = f.pop();
    f.condFlag = v.isNumber() && std::isnan(v.num());
    return Status::Ok;
}
Status opIsInf(Interp&, Frame& f, const Ins&) {
    Value v = f.pop();
    f.condFlag = v.isNumber() && std::isinf(v.num());
    return Status::Ok;
}

Status opLog1(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (numOf(v) <= 0) return in.raiseText(f, "log(" + formatNum(numOf(v)) + ") is not computable");
    f.push(Value::number(static_cast<float>(std::log(double(numOf(v))))));
    return Status::Ok;
}

// log(base, x)
Status opLog2(Interp& in, Frame& f, const Ins&) {
    Value xv = f.pop(), bv = f.pop();
    float x = numOf(xv), base = numOf(bv);
    if (x <= 0 || base <= 0 || base == 1)
        return in.raiseText(f, "log(" + formatNum(base) + "," + formatNum(x) + ") is not computable");
    f.push(Value::number(static_cast<float>(std::log(double(x)) / std::log(double(base)))));
    return Status::Ok;
}

double dTan(double x) {
    const double r = std::fmod(x, 360.0);
    if (std::fmod(r, 180.0) == 0) return 0;
    if (std::fabs(std::fmod(r, 180.0)) == 90) return dSin(r) * HUGE_VAL;
    const double t = std::tan(r * kPi / 180.0);
    return std::fabs(t) <= 1 ? t : 1 / double(static_cast<float>(1 / t));
}
double dAsin(double x) { return std::asin(x) * 180.0 / kPi; }
double dAcos(double x) { return std::acos(x) * 180.0 / kPi; }
double dAtan(double x) { return std::atan(x) * 180.0 / kPi; }

// arctan(x), or the direction of a vector.
Status opArctan(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    float c[3];
    const double r =
        v.isHeap() && vectorParts(in, v, c) ? std::atan2(double(c[1]), double(c[0])) * 180.0 / kPi : dAtan(numOf(v));
    f.push(Value::number(static_cast<float>(r)));
    return Status::Ok;
}

// arctan(a, b) = atan2(b, a) in degrees.
Status opArctan2(Interp&, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    f.push(Value::number(static_cast<float>(std::atan2(double(numOf(b)), double(numOf(a))) * 180.0 / kPi)));
    return Status::Ok;
}

Status opSquare(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (v.isHeap()) {
        Value out;
        Status st = arith(in, f, AK_POW, v, Value::number(2), false, out);
        if (st == Status::Ok) f.push(std::move(out));
        return st;
    }
    f.push(Value::number(numOf(v) * numOf(v)));
    return Status::Ok;
}

// x ** -1, fused: the reciprocal. Zero (and null) give inf, as a float division does.
Status opReciprocal(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (v.isHeap()) {
        Value out;
        Status st = arith(in, f, AK_POW, v, Value::number(-1), false, out);
        if (st == Status::Ok) f.push(std::move(out));
        return st;
    }
    f.push(Value::number(1.0f / numOf(v)));
    return Status::Ok;
}

// lerp(A, B, F) of two numbers, two matrices, two vectors, or two points (turfs or pixlocs).
Status opLerp(Interp& in, Frame& f, const Ins&) {
    Value frac = f.pop(), b = f.pop(), a = f.pop();
    auto pair = [&] { return in.dmOperand(a) + " and " + in.dmOperand(b); };
    auto point = [&](const Value& v) {
        const Atom* t = in.atomOf(v);
        return isPixloc(in, v) || (t && t->tag() == Tag::Turf);
    };
    if (!arithNumeric(frac)) return in.raiseText(f, "lerp factor " + in.dmOperand(frac) + " not a num");
    const float t = numOf(frac);
    if (arithNumeric(a)) {
        if (!arithNumeric(b)) return in.raiseText(f, "type mismatch in lerp " + pair());
        f.push(Value::number(numOf(a) + (numOf(b) - numOf(a)) * t));
        return Status::Ok;
    }
    Value out;
    if (isVector(in, a) || point(a)) {
        if (isVector(in, a) ? !isVector(in, b) : !point(b)) return in.raiseText(f, "type mismatch in lerp " + pair());
        float x[3], y[3];
        const int n = vectorParts(in, a, x), m = vectorParts(in, b, y);
        if (!n) {
            Value p, q;
            Status st = pixlocConstruct(in, f, {a}, p);
            if (st == Status::Ok) st = pixlocConstruct(in, f, {b}, q);
            if (st != Status::Ok) return st;
            pixlocXYZ(in, p, x);
            pixlocXYZ(in, q, y);
        }
        for (int k = 0; k < (n ? 3 : 2); ++k) x[k] += (y[k] - x[k]) * t;
        out = n ? makeVector(in, x[0], x[1], x[2], std::max(n, m)) : makePixloc(in, x[0], x[1], x[2]);
    } else if (!matrixInterpolate(in, a, b, t, out)) {
        return in.raiseText(f, "can't lerp " + pair());
    }
    f.push(std::move(out));
    return Status::Ok;
}

// -1, 0 or 1 for two numbers (null is 0) or two texts; false for any other pair.
bool clampOrder(const Value& a, const Value& b, int& order) {
    if (a.isString() && b.isString()) {
        order = a.str()->view().compare(b.str()->view());
        return true;
    }
    if (!arithNumeric(a) || !arithNumeric(b)) {
        order = 0;
        return (a.isString() && b.isNull()) || (a.isNull() && b.isString());
    }
    order = numOf(a) < numOf(b) ? -1 : numOf(a) > numOf(b) ? 1 : 0;
    return true;
}

// One value into the bounds, which may come in either order: numbers, texts, vectors or pixlocs, all of one kind.
Status clampValue(Interp& in, Frame& f, Value& v, const Value& lo, const Value& hi) {
    auto mismatch = [&](const Value& a, const Value& b) {
        return in.raiseText(f, "type mismatch: cannot compare " + in.dmOperand(a) + " to " + in.dmOperand(b));
    };
    if (Value low, high; vectorPick(in, lo, hi, false, low)) {
        vectorPick(in, lo, hi, true, high);
        Value up, out;
        if (!vectorPick(in, v, low, true, up) || !vectorPick(in, up, high, false, out)) return mismatch(v, low);
        v = std::move(out);
        return Status::Ok;
    }
    int order;
    if (!clampOrder(lo, hi, order)) return mismatch(lo, hi);
    const Value &low = order > 0 ? hi : lo, &high = order > 0 ? lo : hi;
    if (!clampOrder(v, low, order)) return mismatch(v, low);
    if (order < 0) {
        v = low;
        return Status::Ok;
    }
    if (!clampOrder(v, high, order)) return mismatch(v, high);
    if (order > 0) v = high;
    return Status::Ok;
}

// clamp(v, lo, hi). A list has its own elements clamped, from the last on, and is the answer.
Status opClamp(Interp& in, Frame& f, const Ins&) {
    Value hi = f.pop(), lo = f.pop(), v = f.pop();
    if (!v.isList()) {
        if (Status st = clampValue(in, f, v, lo, hi); st != Status::Ok) return st;
        f.push(std::move(v));
        return Status::Ok;
    }
    List* l = v.list();
    for (uint32_t k = l->size(); k-- > 0;) {
        Value e = l->at(k);
        if (Status st = clampValue(in, f, e, lo, hi); st != Status::Ok) return st;
        l->set(k, std::move(e));
    }
    f.push(std::move(v));
    return Status::Ok;
}

// %% : the float modulo keeps the fraction and takes the dividend's sign.
Status modFloat(Interp& in, Frame& f, const Value& a, const Value& b, bool compound, Value& out) {
    ProcInfo* p = compound ? in.userOperator(a, "operator%%=") : nullptr;
    if (!p) p = in.userOperator(a, "operator%%");
    if (p) {
        out = in.callFromNative(p, a, {b});
        return Status::Ok;
    }
    Status st = Status::Ok;
    if (a.isHeap() && !a.isString() && !a.isList() &&
        (pixlocArith(in, f, AK_FMOD, a, b, compound, out, st) || vectorArith(in, f, AK_FMOD, a, b, compound, out, st)))
        return st;
    if (!arithNumeric(a))
        return in.raiseText(f, "type mismatch: " + in.dmOperand(a) + (compound ? " %%= " : " %% ") + in.dmOperand(b));
    if (!b.isNumber() || b.num() == 0) return in.raise(f, "Division by zero");
    out = Value::number(static_cast<float>(std::fmod(double(numOf(a)), double(b.num()))));
    return Status::Ok;
}
Status opModFloat(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop(), out;
    Status s = modFloat(in, f, a, b, false, out);
    if (s == Status::Ok) f.push(std::move(out));
    return s;
}
Status opModFloatAssign(Interp& in, Frame& f, const Ins& i) {
    Value b = f.pop(), a, out;
    Place at;
    Status s = readPlace(in, f, static_cast<int32_t>(i.a), at, a);
    if (s == Status::Ok) s = modFloat(in, f, a, b, true, out);
    return s == Status::Ok ? writePlace(in, f, at, std::move(out)) : s;
}

// noise_hash(["default",] numbers...) or of a list of them: XXH32 over the values' 32 bits, as a fraction.
Status opNoiseHash(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    std::vector<Value> a(n);
    for (uint32_t k = n; k-- > 0;) a[k] = f.pop();
    if (!a.empty() && a[0].isString()) a.erase(a.begin());
    if (a.size() == 1 && a[0].isList()) {
        const Value l = a[0];
        a.assign(l.list()->begin(), l.list()->end());
    }
    if (a.empty()) return in.raise(f, "empty noise_hash");
    std::vector<uint32_t> w;
    for (const Value& v : a) {
        const float x = v.isNumber() ? v.num() : 0;
        w.push_back(v.isHeap() ? v.isString() ? v.str()->id() : v.datum()->id() : std::bit_cast<uint32_t>(x));
    }
    constexpr uint32_t p1 = 0x9e3779b1, p2 = 0x85ebca77, p3 = 0xc2b2ae3d, p4 = 0x27d4eb2f, p5 = 0x165667b1, seed = ~0u;
    size_t at = 0;
    uint32_t h = seed + p5;
    if (w.size() >= 4) {
        uint32_t lane[4] = {seed + p1 + p2, seed + p2, seed, seed - p1};
        for (; w.size() - at >= 4; at += 4)
            for (size_t k = 0; k < 4; ++k) lane[k] = std::rotl(lane[k] + w[at + k] * p2, 13) * p1;
        h = std::rotl(lane[0], 1) + std::rotl(lane[1], 7) + std::rotl(lane[2], 12) + std::rotl(lane[3], 18);
    }
    h += static_cast<uint32_t>(w.size() * 4);
    for (; at < w.size(); ++at) h = std::rotl(h + w[at] * p3, 17) * p4;
    h = (h ^ (h >> 15)) * p2;
    h = (h ^ (h >> 13)) * p3;
    h = (h ^ (h >> 16)) & ~0xffu;
    f.push(Value::number(static_cast<float>(h) / 4294967296.0f));
    return Status::Ok;
}

// min(list) / max(list): the list folds with the element first. Anything else is its own answer.
template <bool Max>
Status opMinMaxList(Interp& in, Frame& f, const Ins&) {
    Value lv = f.pop();
    if (!lv.isList() || lv.list()->size() == 0) {
        f.push(lv.isList() ? Value() : std::move(lv));
        return Status::Ok;
    }
    List* l = lv.list();
    Value acc = l->at(0);
    for (uint32_t k = 1; k < l->size(); ++k) {
        Value r;
        Status s = minMaxPair(in, f, l->at(k), acc, Max, r);
        if (s != Status::Ok) return s;
        acc = std::move(r);
    }
    f.push(std::move(acc));
    return Status::Ok;
}

}  // namespace

bool typeMatches(Interp& in, const Value& v, const Value& t) {
    if (in.atomOf(v) && t.tag() == Tag::DatumType) return in.prog.isA(int(v.datum()->vmFlags), int(t.immediateId()));
    if (v.isHeap() && v.tag() == Tag::Image && v.datum()->frozen()) return false;  // an appearance is of no type
    int vt = in.typeOf(v), tt = in.typeOf(t);
    if (v.isList() && v.list()->role() == List::kFilters && !v.list()->liveEntries()) return false;
    if (v.isList() && v.list()->role() == List::kAlist) return vt == tt && tt >= 0;
    if (v.isList() && static_cast<uint8_t>(t.tag()) == 0x28) return true;  // the /list type constant
    if (v.isList() && t.isList() && t.list()->role() == List::kPlain) return true;
    return v.tag() != Tag::DatumType && in.prog.isA(vt, tt);
}

namespace {

Status opIsType(Interp& in, Frame& f, const Ins&) {  // istype(value, typepath)
    Value t = f.pop(), v = f.pop();
    bool r = typeMatches(in, v, t);
    f.condFlag = r;
    f.push(boolv(r));
    return Status::Ok;
}

Status opAsType(Interp& in, Frame& f, const Ins&) {  // astype(value, typepath): the value when istype holds, else null
    Value t = f.pop(), v = f.pop();
    if (typeMatches(in, v, t))
        f.push(std::move(v));
    else
        f.push(Value());
    return Status::Ok;
}

Status opRandSeed(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    in.seedRandom(static_cast<uint32_t>(toI64(numOf(v))));
    return Status::Ok;
}

// pick(L): one element of a list, or the value itself.
Status opPickOne(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (v.isList()) {
        List* l = v.list();
        if (l->size() == 0) return in.raise(f, "pick() from empty list");
        f.push(l->at(static_cast<uint32_t>(intn(in, l->size()))));
        return Status::Ok;
    }
    intn(in, 1);
    f.push(std::move(v));
    return Status::Ok;
}

// roll(N, Sides) and roll("NdS+K"): the sum of N dice. A string with no 'd' is a plain count of sides.
int64_t rollDice(Interp& in, int64_t n, int64_t sides) {
    int64_t t = 0;
    for (int64_t k = 0; k < n; ++k) t += 1 + intn(in, std::max<int64_t>(sides, 1));
    return t;
}
Status opRoll2(Interp& in, Frame& f, const Ins&) {
    Value sd = f.pop(), n = f.pop();
    f.push(Value::number(static_cast<float>(rollDice(in, toI64(numOf(n)), toI64(numOf(sd))))));
    return Status::Ok;
}
Status opRoll1(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (v.isNumber()) {
        f.push(Value::number(static_cast<float>(rollDice(in, 1, toI64(v.num())))));
        return Status::Ok;
    }
    std::string s = v.isString() ? std::string(v.str()->view()) : std::string();
    char* e = nullptr;
    long n = std::strtol(s.c_str(), &e, 10);
    if (e == s.c_str()) return in.raise(f, "Invalid dice value.");
    long sides = 0, add = 0;
    if (*e == 'd' || *e == 'D') {
        char* e2 = nullptr;
        sides = std::strtol(e + 1, &e2, 10);
        if (e2 == e + 1) return in.raise(f, "Invalid dice value.");
        if (*e2 == '+' || *e2 == '-') add = std::strtol(e2, nullptr, 10);
        f.push(Value::number(static_cast<float>(rollDice(in, n, sides) + add)));
    } else {
        f.push(Value::number(static_cast<float>(rollDice(in, 1, n))));
    }
    return Status::Ok;
}

}  // namespace

void registerMathOps() {
    reg(0x57, opRoll2, "ROLL2");
    reg(0x5f, opRoll1, "ROLL");
    reg(0xc2, opMath1<fastSin>, "FASTSIN");
    reg(0xc3, opMath1<fastCos>, "FASTCOS");
    reg(0x144, opMath1<fastTan>, "FASTTAN");
    reg(0x184, opMath1<dTan>, "TAN");
    reg(0xc4, opMath1<dAsin>, "ARCSIN");
    reg(0xc5, opMath1<dAcos>, "ARCCOS");
    reg(0x145, opArctan, "ARCTAN");
    reg(0x146, opArctan2, "ARCTAN2");
    reg(0x32, opLog2, "LOG2");
    reg(0x172, opNoiseHash, "NOISE_HASH");
    reg(0x173, opSquare, "SQUARE");
    reg(0x174, opReciprocal, "RECIPROCAL");
    reg(0x187, opLerp, "LERP");
    reg(0x14a, opClamp, "CLAMP");
    reg(0x176, opModFloat, "MODFLOAT");
    reg(0x177, opModFloatAssign, "MODFLOATA");
    reg(0xd0, opMinMaxList<false>, "MINLIST");
    reg(0xd1, opMinMaxList<true>, "MAXLIST");
    reg(0xda, opRandSeed, "RANDSEED");
    reg(0xd2, opPickOne, "PICK1");
    reg(0x68, opMath1<dAbs>, "ABS");
    reg(0x69, opSqrt, "SQRT");
    reg(0x43, opMath1<dFloor, true>, "ROUND1");
    reg(0x44, opRound2, "ROUND2");
    reg(0x169, opMath1<dCeil, true>, "CEIL");
    reg(0x16a, opMath1<dTrunc, true>, "TRUNC");
    reg(0x16b, opMath1<dFract, true>, "FRACT");
    reg(0x182, opMath1<dSin>, "SIN");
    reg(0x183, opMath1<dCos>, "COS");
    reg(0x186, opSign, "SIGN");
    reg(0x16c, opIsNaN, "ISNAN");
    reg(0x16d, opIsInf, "ISINF");
    reg(0x31, opLog1, "LOG");
    reg(OP_PROB, opProb, "PROB");
    reg(OP_RAND1, opRand1, "RAND1");
    reg(OP_RAND2, opRand2, "RAND2");
    reg(0xa5, opMinMax<false>, "MIN");
    reg(0xa6, opMinMax<true>, "MAX");
    reg(0x7d, opIsType, "ISTYPE2");
    reg(0x185, opAsType, "ASTYPE");
}

}  // namespace within::vm
