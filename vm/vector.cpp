// /vector: x, y, z and len (2 or 3 components), size its magnitude. A compound operator changes the vector it is
// applied to, and so do Normalize(), Turn() and a write to size; Interpolate() makes a new one.
#include <algorithm>
#include <cctype>
#include <cmath>

#include "opcodes.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

namespace {

struct Vec {
    float c[3] = {0, 0, 0};
    int len = 2;
};

uint16_t slot(Interp& in, const char* n) {
    const DmString* s = in.heap.strings().find(n);
    return s ? in.prog.types[size_t(in.prog.vectorType)]->ot->slotOf(s) : ObjType::kNoSlot;
}

float get(Interp& in, Datum* d, const char* n) {
    uint16_t s = slot(in, n);
    return s == ObjType::kNoSlot ? 0.0f : numOf(d->get(s));
}

void put(Interp& in, Datum* d, const char* n, float v) {
    uint16_t s = slot(in, n);
    if (s != ObjType::kNoSlot) d->set(s, Value::number(v));
}

Vec read(Interp& in, const Value& v) {
    Vec r;
    Datum* d = v.datum();
    r.c[0] = get(in, d, "x");
    r.c[1] = get(in, d, "y");
    r.c[2] = get(in, d, "z");
    r.len = get(in, d, "len") == 3 ? 3 : 2;
    return r;
}

void write(Interp& in, const Value& v, const Vec& r) {
    Datum* d = v.datum();
    put(in, d, "x", r.c[0]);
    put(in, d, "y", r.c[1]);
    put(in, d, "z", r.len == 3 ? r.c[2] : 0.0f);
    put(in, d, "len", static_cast<float>(r.len));
}

// Two or three numbers as a vector; null counts as 0.
Status fromNumbers(Interp& in, Frame& f, const Value* v, uint32_t n, Vec& out) {
    if (n < 2 || n > 3) return in.raise(f, "bad vector size");
    out.len = static_cast<int>(n);
    for (uint32_t k = 0; k < n; ++k) {
        if (!arithNumeric(v[k]))
            return in.raiseText(
                f, "argument " + std::to_string(k + 1) + " in vector() is non-numeric: " + in.dmOperand(v[k]));
        out.c[k] = numOf(v[k]);
    }
    return Status::Ok;
}

// A list operand reads as the vector of its numbers. False for anything but a vector or a list.
bool operand(Interp& in, Frame& f, const Value& v, Vec& out, Status& st) {
    if (isVector(in, v)) {
        out = read(in, v);
        return true;
    }
    if (!v.isList()) return false;
    const std::vector<Value> n(v.list()->begin(), v.list()->end());
    st = fromNumbers(in, f, n.data(), static_cast<uint32_t>(n.size()), out);
    return true;
}

float magnitude(const Vec& v) {
    return static_cast<float>(std::sqrt(double(v.c[0]) * v.c[0] + double(v.c[1]) * v.c[1] + double(v.c[2]) * v.c[2]));
}

// "1,2", "1x2x3": numbers with a comma or an x after each; one after the last is let through.
const char* fromText(const std::string& s, Vec& out) {
    const char* p = s.c_str();
    int n = 0;
    while (*p) {
        const char* d = p;
        while (std::isspace(static_cast<unsigned char>(*d))) ++d;
        if (*d == '+' || *d == '-') ++d;
        float v = 0;
        if (d[0] == '0' && (d[1] == 'x' || d[1] == 'X')) {  // the x parts two numbers, it does not start a hex one
            p = d + 1;
        } else {
            char* end = nullptr;
            v = std::strtof(p, &end);
            if (end == p) return "bad vector string";
            p = end;
        }
        if (n == 3) return "bad vector size";
        out.c[n++] = v;
        while (std::isspace(static_cast<unsigned char>(*p))) ++p;
        if (!*p) break;
        if (*p != ',' && *p != 'x' && *p != 'X') return "bad vector string";
        ++p;
    }
    out.len = n;
    return n < 2 ? "bad vector size" : nullptr;
}

// Around an axis, by its length in degrees.
void turnAround(Vec& v, const Vec& axis, double sign) {
    const double deg =
        std::sqrt(double(axis.c[0]) * axis.c[0] + double(axis.c[1]) * axis.c[1] + double(axis.c[2]) * axis.c[2]);
    if (deg == 0) return;
    const double k[3] = {axis.c[0] / deg, axis.c[1] / deg, axis.c[2] / deg};
    const double turn = std::fmod(sign * deg, 360.0);
    const bool quarter = std::fmod(turn, 90.0) == 0;
    double s = std::sin(turn * M_PI / 180.0), c = std::cos(turn * M_PI / 180.0);
    if (quarter) s = std::round(s), c = std::round(c);
    const double x = v.c[0], y = v.c[1], z = v.c[2], d = (x * k[0] + y * k[1] + z * k[2]) * (1 - c);
    v.c[0] = float(x * c + (k[1] * z - k[2] * y) * s + k[0] * d);
    v.c[1] = float(y * c + (k[2] * x - k[0] * z) * s + k[1] * d);
    v.c[2] = float(z * c + (k[0] * y - k[1] * x) * s + k[2] * d);
}

}  // namespace

// A quarter turn is exact.
void turnPoint(float& x, float& y, double deg) {
    deg = std::fmod(deg, 360.0);
    if (deg < 0) deg += 360;
    float s, c;
    if (deg == 0 || deg == 90 || deg == 180 || deg == 270) {
        s = deg == 90 ? 1.0f : deg == 270 ? -1.0f : 0.0f;
        c = deg == 0 ? 1.0f : deg == 180 ? -1.0f : 0.0f;
    } else {
        s = float(std::sin(deg * M_PI / 180.0));
        c = float(std::cos(deg * M_PI / 180.0));
    }
    const float to = x * c - y * s;
    y = x * s + y * c;
    x = to;
}

bool isVector(Interp& in, const Value& v) {
    return in.prog.vectorType >= 0 && v.isHeap() && !v.isString() && !v.isList() && in.typeOf(v) == in.prog.vectorType;
}

namespace {
template <class F>
Value mapped(Interp& in, const Vec& v, F&& fn) {
    float c[3] = {0, 0, 0};
    for (int k = 0; k < v.len; ++k) c[k] = static_cast<float>(fn(double(v.c[k]), k));
    return makeVector(in, c[0], c[1], c[2], v.len);
}
}  // namespace

// The components of a vector and how many there are, 0 for anything else.
int vectorParts(Interp& in, const Value& v, float (&c)[3]) {
    if (!isVector(in, v)) return 0;
    const Vec r = read(in, v);
    std::copy(r.c, r.c + 3, c);
    return r.len;
}

// fn over the components; false when v is no vector.
bool vectorMap(Interp& in, const Value& v, double (*fn)(double), Value& out) {
    if (!isVector(in, v)) return false;
    out = mapped(in, read(in, v), [&](double x, int) { return fn(x); });
    return true;
}

// round(V, step) of a vector or a pixloc: the step is a number or a vector of steps.
bool vectorRound(Interp& in, Frame& f, const Value& v, const Value& step, Value& out, Status& st) {
    const bool point = isPixloc(in, v);
    if (!point && !isVector(in, v)) return false;
    Vec a, s;
    if (point)
        pixlocXYZ(in, v, a.c);
    else
        a = read(in, v);
    if (isVector(in, step))
        s = read(in, step);
    else
        s.c[0] = s.c[1] = s.c[2] = numOf(step);
    for (int k = 0; k < a.len; ++k)
        if (s.c[k] == 0) {
            st = in.raise(f, "division by zero");
            return true;
        }
    if (point) {
        for (int k = 0; k < 2; ++k) a.c[k] = float(std::floor(a.c[k] / double(s.c[k]) + 0.5) * double(s.c[k]));
        out = makePixloc(in, a.c[0], a.c[1], a.c[2]);
        return true;
    }
    out = mapped(in, a, [&](double x, int k) { return std::floor(x / double(s.c[k]) + 0.5) * double(s.c[k]); });
    return true;
}

// The smaller or larger of two vectors, or of two pixlocs, component by component; false for any other pair.
bool vectorPick(Interp& in, const Value& a, const Value& b, bool larger, Value& out) {
    float x[3], y[3], c[3];
    const int n = vectorParts(in, a, x), m = vectorParts(in, b, y);
    const bool points = !n && !m && isPixloc(in, a) && isPixloc(in, b);
    if (points) {
        pixlocXYZ(in, a, x);
        pixlocXYZ(in, b, y);
    } else if (!n || !m) {
        return false;
    }
    for (int k = 0; k < 3; ++k) c[k] = larger ? std::max(x[k], y[k]) : std::min(x[k], y[k]);
    out = points ? makePixloc(in, c[0], c[1], c[2]) : makeVector(in, c[0], c[1], c[2], std::max(n, m));
    return true;
}

Value makeVector(Interp& in, float x, float y, float z, int len) {
    Value v = in.instantiate(in.prog.vectorType);
    Vec r;
    r.c[0] = x;
    r.c[1] = y;
    r.c[2] = z;
    r.len = len;
    write(in, v, r);
    return v;
}

// vector(x, y[, z]), vector(list), vector(another vector), or text such as "1,2" or "1x2x3".
Status vectorConstruct(Interp& in, Frame& f, const std::vector<Value>& a, Value& out) {
    Vec r;
    if (a.size() == 1 && isPixloc(in, a[0])) {
        pixlocXYZ(in, a[0], r.c);
        out = makeVector(in, r.c[0], r.c[1], r.c[2], 3);
        return Status::Ok;
    }
    Status st = Status::Ok;
    if (a.size() == 1 && a[0].isString()) {
        if (const char* why = fromText(std::string(a[0].str()->view()), r)) return in.raise(f, "%s", why);
    } else if (a.size() != 1 || !operand(in, f, a[0], r, st)) {
        st = fromNumbers(in, f, a.data(), static_cast<uint32_t>(a.size()), r);
    }
    if (st == Status::Ok) out = makeVector(in, r.c[0], r.c[1], r.c[2], r.len);
    return st;
}

// new /vector(...) onto the object already made.
Status vectorFill(Interp& in, Frame& f, const Value& obj, const std::vector<Value>& a) {
    Value made;
    const Status st = vectorConstruct(in, f, a, made);
    if (st == Status::Ok) write(in, obj, read(in, made));
    return st;
}

std::string vectorText(Interp& in, const Value& v) {
    Vec r = read(in, v);
    std::string s = "vector(" + formatNum(r.c[0]) + "," + formatNum(r.c[1]);
    if (r.len == 3) s += "," + formatNum(r.c[2]);
    return s + ")";
}

bool vectorGet(Interp& in, const Value& v, std::string_view name, Value& out) {
    if (name != "size") return false;
    out = Value::number(magnitude(read(in, v)));
    return true;
}

// A write to size rescales the vector (a zero vector stays zero); len 2 drops z; z is read-only at len 2.
bool vectorSet(Interp& in, Frame& f, const Value& v, std::string_view name, const Value& val, Status& st) {
    st = Status::Ok;
    if (name == "size") {
        Vec r = read(in, v);
        float m = magnitude(r);
        if (m != 0)
            for (float& c : r.c) c *= numOf(val) / m;
        write(in, v, r);
        return true;
    }
    if (name == "len") {
        Vec r = read(in, v);
        const int len = static_cast<int>(numOf(val));
        if (len != 2 && len != 3) {
            st = in.raise(f, "bad vector size");
            return true;
        }
        r.len = len;
        write(in, v, r);
        return true;
    }
    if (name == "z" && read(in, v).len == 2) {
        st = in.raise(f, "cannot write to vector/var/z");
        return true;
    }
    return false;
}

// V[i], 1-based.
bool vectorAt(Interp& in, const Value& v, int64_t i, Value& out) {
    const Vec r = read(in, v);
    if (i < 1 || i > r.len) return false;
    out = Value::number(r.c[i - 1]);
    return true;
}

Status vectorPut(Interp& in, Frame& f, const Value& v, int64_t i, const Value& val) {
    Vec r = read(in, v);
    if (i < 1 || i > r.len) return in.raise(f, "list index out of bounds");
    r.c[i - 1] = numOf(val);
    write(in, v, r);
    return in.raise(f, "cannot write to indexed value in this type of list");
}

Value vectorNeg(Interp& in, const Value& v) {
    Vec r = read(in, v);
    return makeVector(in, -r.c[0], -r.c[1], -r.c[2], r.len);
}

bool vectorArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out,
                 Status& st) {
    if (!isVector(in, a)) return false;
    st = Status::Ok;
    Vec x = read(in, a), y;
    if (kind == AK_ADD && in.atomOf(b) && in.atomOf(b)->tag() == Tag::Turf) {
        st = in.raiseText(f, "unexpected argument in pixloc(): " + vectorText(in, a));
        return true;
    }
    const bool vb = operand(in, f, b, y, st);
    if (st != Status::Ok) return true;
    auto mismatch = [&](const char* sym) {
        st = in.raiseText(
            f, "type mismatch: " + vectorText(in, a) + " " + sym + (compound ? "= " : " ") + in.dmOperand(b));
        return true;
    };
    Vec r = x;
    if (kind == AK_ADD || kind == AK_SUB) {
        if (!vb) return mismatch(kind == AK_ADD ? "+" : "-");
        r.len = std::max(x.len, y.len);
        for (int k = 0; k < 3; ++k) r.c[k] = kind == AK_ADD ? x.c[k] + y.c[k] : x.c[k] - y.c[k];
    } else if (kind == AK_MUL || (b.isList() && (kind == AK_DIV || kind == AK_MOD || kind == AK_FMOD))) {
        if (transformPoint(in, b, r.c[0], r.c[1])) {
        } else if (vb) {
            r.len = std::max(x.len, y.len);
            for (int k = 0; k < 3; ++k) r.c[k] = x.c[k] * y.c[k];
        } else if (arithNumeric(b)) {
            for (float& c : r.c) c *= numOf(b);
        } else {
            return mismatch("*");
        }
    } else if (kind == AK_DIV) {
        if (vb) {
            r.len = std::max(x.len, y.len);
            for (int k = 0; k < r.len; ++k) {
                if (y.c[k] == 0) {
                    st = in.raise(f, "division by zero");
                    return true;
                }
                r.c[k] = x.c[k] / y.c[k];
            }
        } else if (arithNumeric(b)) {
            if (numOf(b) == 0) {
                st = in.raise(f, "Division by zero");
                return true;
            }
            for (float& c : r.c) c /= numOf(b);
        } else {
            return mismatch("/");
        }
    } else if (kind == AK_MOD || kind == AK_FMOD) {
        const bool whole = kind == AK_MOD;
        if (!vb && !arithNumeric(b)) return mismatch(whole ? "%" : "%%");
        for (int k = 0; k < x.len; ++k) {
            const float by = vb ? y.c[k] : numOf(b), to = whole ? std::trunc(by) : by;
            if (to == 0) {
                st = in.raise(f, whole || vb ? "division by zero" : "Division by zero");
                return true;
            }
            r.c[k] = std::fmod(whole ? std::trunc(x.c[k]) : x.c[k], to);
        }
    } else {
        return false;  // the rest are the ordinary datum rules
    }
    if (compound) {
        write(in, a, r);
        out = a;
    } else {
        out = makeVector(in, r.c[0], r.c[1], r.c[2], r.len);
    }
    return true;
}

Status vectorMethod(Interp& in, Frame& f, const Value& recv, const std::string& name, std::vector<Value>& args,
                    Value& out, bool& handled) {
    handled = true;
    Vec v = read(in, recv), o;
    if (name == "Normalize") {
        float m = magnitude(v);
        if (m != 0)
            for (float& c : v.c) c /= m;
        write(in, recv, v);
        out = recv;
    } else if (name == "Turn") {  // by an angle in the plane; three components turn around an axis
        if (args.size() != 1) return in.raise(f, "wrong number of arguments in Turn()");
        if (v.len == 3) {
            if (!isVector(in, args[0]) || (o = read(in, args[0])).len != 3) return in.raise(f, "bad vector in Turn()");
            turnAround(v, o, -1);
        } else {
            if (!args[0].isNumber()) return in.raise(f, "bad angle");
            turnPoint(v.c[0], v.c[1], args[0].num());
        }
        write(in, recv, v);
        out = recv;
    } else if (name == "Copy") {
        out = makeVector(in, v.c[0], v.c[1], v.c[2], v.len);
    } else if (name == "Dot" || name == "Cross" || name == "Interpolate") {
        if (args.empty() || !isVector(in, args[0])) return in.raise(f, "bad vector in %s()", name.c_str());
        o = read(in, args[0]);
        if (name == "Dot") {
            out = Value::number(v.c[0] * o.c[0] + v.c[1] * o.c[1] + v.c[2] * o.c[2]);
        } else if (name == "Cross") {
            out = makeVector(in, v.c[1] * o.c[2] - v.c[2] * o.c[1], v.c[2] * o.c[0] - v.c[0] * o.c[2],
                             v.c[0] * o.c[1] - v.c[1] * o.c[0], 3);
        } else {
            float t = args.size() > 1 ? numOf(args[1]) : 0.0f;
            out = makeVector(in, v.c[0] + (o.c[0] - v.c[0]) * t, v.c[1] + (o.c[1] - v.c[1]) * t,
                             v.c[2] + (o.c[2] - v.c[2]) * t, std::max(v.len, o.len));
        }
    } else {
        handled = false;
    }
    return Status::Ok;
}

// turn(V, angle) or turn(V, axis): a turned copy, the other way round from Turn().
Status vectorTurned(Interp& in, Frame& f, const Value& v, const Value& by, Value& out) {
    Vec r = read(in, v);
    if (r.len == 3) {
        if (!isVector(in, by)) return in.raise(f, "3D rotation must be around a vector");
        turnAround(r, read(in, by), 1);
    } else {
        if (!by.isNumber()) return in.raise(f, "bad angle");
        turnPoint(r.c[0], r.c[1], -double(by.num()));
    }
    out = makeVector(in, r.c[0], r.c[1], r.c[2], r.len);
    return Status::Ok;
}

}  // namespace within::vm
