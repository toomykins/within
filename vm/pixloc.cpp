// /pixloc: a point in map pixels, 1-based, with the z level it is on. loc is the turf under it, step_x and step_y how
// far it is from that turf's corner; all three follow x, y and z.
#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "opcodes.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

namespace {

struct Point {
    float x = 0, y = 0, z = 0;
};

float& part(Point& p, int i) { return i == 0 ? p.x : i == 1 ? p.y : p.z; }

uint16_t slot(Interp& in, int i) {
    const DmString* names[3] = {in.prog.nm.x, in.prog.nm.y, in.prog.nm.z};
    return in.prog.types[size_t(in.prog.pixlocType)]->ot->slotOf(names[i]);
}

Point read(Interp& in, const Value& v) {
    Point p;
    for (int i = 0; i < 3; ++i) part(p, i) = numOf(v.datum()->peek(slot(in, i)));
    return p;
}

void write(Interp& in, const Value& v, Point p) {
    for (int i = 0; i < 3; ++i) v.datum()->set(slot(in, i), Value::number(part(p, i)));
}

float tileSize(Interp& in) { return float(std::max(1, in.iconSize())); }
// The nearest tile of the map, from 0: a point beyond the edge has a step beyond its tile.
int tileOf(Interp& in, float at, int tiles) {
    return int(std::clamp(std::floor((at - 1) / tileSize(in)), 0.0f, float(std::max(tiles, 1) - 1)));
}
float stepOf(Interp& in, float at, int tiles) { return at - 1 - float(tileOf(in, at, tiles)) * tileSize(in); }

Atom* turfUnder(Interp& in, const Point& p) {
    return in.turfAt(tileOf(in, p.x, in.maxX()) + 1, tileOf(in, p.y, in.maxY()) + 1, int(p.z));
}

float slotNum(Interp& in, Atom* a, const char* n) {
    const uint16_t s = a->type()->slotOf(in.heap.strings().find(n));
    return s == ObjType::kNoSlot ? 0.0f : numOf(a->get(s));
}

// Two numbers of a vector to move a point by.
bool offsetOf(Interp& in, const Value& v, float& x, float& y) {
    Value a, b;
    if (!isVector(in, v) || !vectorAt(in, v, 1, a) || !vectorAt(in, v, 2, b)) return false;
    x = a.num(), y = b.num();
    return true;
}

}  // namespace

bool isPixloc(Interp& in, const Value& v) {
    return in.prog.pixlocType >= 0 && v.isHeap() && !v.isString() && !v.isList() && in.typeOf(v) == in.prog.pixlocType;
}

Value makePixloc(Interp& in, float x, float y, float z) {
    Value v = in.instantiate(in.prog.pixlocType);
    write(in, v, {x, y, z});
    return v;
}

void pixlocXYZ(Interp& in, const Value& v, float (&c)[3]) {
    Point p = read(in, v);
    for (int i = 0; i < 3; ++i) c[i] = part(p, i);
}

std::string pixlocText(Interp& in, const Value& v) {
    const Point p = read(in, v);
    return "pixloc(" + formatNum(p.x) + "," + formatNum(p.y) + "," + formatNum(p.z) + ")";
}

// pixloc(x, y, z), or an atom or another pixloc, moved by two numbers if they are given.
Status pixlocConstruct(Interp& in, Frame& f, const std::vector<Value>& a, Value& out) {
    if (a.empty()) return Status::Ok;
    Point p;
    if (a[0].isNumber()) {
        for (size_t i = 0; i < a.size() && i < 3; ++i) {
            if (!a[i].isNumber()) return in.raiseText(f, "bad argument in pixloc(): " + in.dmOperand(a[i]));
            part(p, int(i)) = a[i].num();
        }
        if (a.size() != 3) return in.raise(f, "pixloc(x,y,z) requires 3 numbers");
        if (p.z < 1 || p.z > float(in.maxZ()))
            return in.raise(f, "z=%s is out of bounds in pixloc()", formatNum(p.z).c_str());
        out = makePixloc(in, p.x, p.y, p.z);
        return Status::Ok;
    }
    Value from = isPixloc(in, a[0]) ? a[0] : boundPixloc(in, in.atomOf(a[0]), kSouthwest);
    if (from.isNull() && in.atomOf(a[0])) return Status::Ok;  // off the map: null
    if (from.isNull()) return in.raiseText(f, "unexpected argument in pixloc(): " + in.dmOperand(a[0]));
    p = read(in, from);
    if (a.size() == 2 && isVector(in, a[1])) {
        Value x, y;
        vectorAt(in, a[1], 1, x), vectorAt(in, a[1], 2, y);
        out = makePixloc(in, p.x + numOf(x), p.y + numOf(y), p.z);
        return Status::Ok;
    }
    if (a.size() == 2 || (a.size() > 2 && !a[1].isNumber()))
        return in.raiseText(f, "bad argument in pixloc(): " + in.dmOperand(a[1]));
    if (a.size() > 2) {
        if (!a[2].isNumber()) return in.raiseText(f, "bad argument in pixloc(): " + in.dmOperand(a[2]));
        p.x += a[1].num(), p.y += a[2].num();
    }
    out = makePixloc(in, p.x, p.y, p.z);
    return Status::Ok;
}

Status pixlocMethod(Interp& in, Frame& f, const Value& recv, std::string_view name, const std::vector<Value>& args,
                    Value& out, bool& handled) {
    const Point p = read(in, recv);
    handled = true;
    if (name == "Copy") {
        out = makePixloc(in, p.x, p.y, p.z);
    } else if (name == "Normalize") {
        out = recv;
    } else if (name == "Interpolate") {  // on its own z level
        if (args.size() != 2) return in.raise(f, "wrong number of arguments in Interpolate()");
        if (!isPixloc(in, args[0])) return in.raise(f, "bad pixloc in Interpolate()");
        const Point q = read(in, args[0]);
        const float t = numOf(args[1]);
        out = makePixloc(in, p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t, p.z);
    } else {
        handled = false;
    }
    return Status::Ok;
}

bool pixlocGet(Interp& in, const Value& v, std::string_view name, Value& out) {
    const Point p = read(in, v);
    if (name == "loc") {
        Atom* t = turfUnder(in, p);
        out = t ? Value::of(t) : Value();
    } else if (name == "step_x") {
        out = Value::number(stepOf(in, p.x, in.maxX()));
    } else if (name == "step_y") {
        out = Value::number(stepOf(in, p.y, in.maxY()));
    } else {
        return false;
    }
    return true;
}

// loc moves the point to another turf and keeps its step; a z level that is not there is refused.
bool pixlocSet(Interp& in, Frame& f, const Value& v, std::string_view name, const Value& val, Status& st) {
    st = Status::Ok;
    Point p = read(in, v);
    const float sz = tileSize(in);
    if (name == "x") {
        p.x = numOf(val);
    } else if (name == "y") {
        p.y = numOf(val);
    } else if (name == "z") {
        p.z = numOf(val);
        if (p.z < 1 || p.z > float(in.maxZ())) {
            st = in.raise(f, "turf out of bounds");
            return true;
        }
    } else if (name == "step_x") {
        p.x = float(tileOf(in, p.x, in.maxX())) * sz + 1 + numOf(val);
    } else if (name == "step_y") {
        p.y = float(tileOf(in, p.y, in.maxY())) * sz + 1 + numOf(val);
    } else if (name == "loc") {
        Atom* t = in.atomOf(val);
        if (!t || t->tag() != Tag::Turf) {
            st = in.raise(f, "bad turf");
            return true;
        }
        int x, y, z;
        in.coordsOf(t, x, y, z);
        p = {float(x - 1) * sz + 1 + stepOf(in, p.x, in.maxX()), float(y - 1) * sz + 1 + stepOf(in, p.y, in.maxY()),
             float(z)};
    } else {
        return false;
    }
    write(in, v, p);
    return true;
}

// A point and a vector make a point, two points the vector between them. A compound operator moves the point itself.
bool pixlocArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out,
                 Status& st) {
    st = Status::Ok;
    if ((kind == AK_DIV || kind == AK_MOD || kind == AK_FMOD) && isPixloc(in, a)) {  // the vector it is from 0,0
        const Point p = read(in, a);
        out = makeVector(in, p.x, p.y, 0, 2);
        return vectorArith(in, f, kind, Value(out), b, true, out, st);
    }
    if (kind != AK_ADD && kind != AK_SUB) return false;
    float dx = 0, dy = 0;
    if (kind == AK_ADD && isPixloc(in, b) && offsetOf(in, a, dx, dy)) {
        const Point p = read(in, b);
        out = makePixloc(in, p.x + dx, p.y + dy, p.z);
        return true;
    }
    if (!isPixloc(in, a)) return false;
    if (b.isList()) {
        Value by;
        st = vectorConstruct(in, f, {b}, by);
        return st != Status::Ok || pixlocArith(in, f, kind, a, by, compound, out, st);
    }
    Point p = read(in, a);
    if (kind == AK_SUB && isPixloc(in, b)) {
        const Point q = read(in, b);
        out = makeVector(in, p.x - q.x, p.y - q.y, 0, 2);
        return true;
    }
    if (!offsetOf(in, b, dx, dy)) {
        st = in.raiseText(f, "type mismatch: " + pixlocText(in, a) + (kind == AK_ADD ? " +" : " -") +
                                 (compound ? "= " : " ") + in.dmOperand(b));
        return true;
    }
    p.x += kind == AK_ADD ? dx : -dx, p.y += kind == AK_ADD ? dy : -dy;
    if (compound) {
        write(in, a, p);
        out = a;
    } else {
        out = makePixloc(in, p.x, p.y, p.z);
    }
    return true;
}

// A turf takes part in - as the pixloc of its corner, and in + when a vector is added; false for any other sum.
bool turfArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, Value& out, Status& st) {
    Atom* t = in.atomOf(a);
    if (!t || t->tag() != Tag::Turf || !(kind == AK_SUB || (kind == AK_ADD && isVector(in, b)))) return false;
    out = boundPixloc(in, t, kSouthwest);
    return pixlocArith(in, f, kind, Value(out), b, true, out, st);
}

// fn over x and y; false when v is no pixloc. The fraction is taken from the corner before the first turf.
bool pixlocMap(Interp& in, const Value& v, double (*fn)(double), bool fraction, Value& out) {
    if (!isPixloc(in, v)) return false;
    const Point p = read(in, v);
    const float from = fraction ? 1 - tileSize(in) : 0;
    out = makePixloc(in, float(fn(p.x)) + from, float(fn(p.y)) + from, p.z);
    return true;
}

// Where `v`, a pixloc or a vector from where the movable stands, puts it: the turf, and its step on that turf.
bool pixelTarget(Interp& in, Atom* mover, const Value& v, PixelSpot& spot) {
    Point p;
    if (isPixloc(in, v)) {
        p = read(in, v);
    } else {
        float dx, dy;
        const Value from = offsetOf(in, v, dx, dy) ? boundPixloc(in, mover, kSouthwest) : Value();
        if (from.isNull()) return false;
        p = read(in, from);
        p.x += dx, p.y += dy;
    }
    // Off the map it is the nearest turf, and a step that reaches out from it.
    const int tx = tileOf(in, p.x, in.maxX());
    const int ty = tileOf(in, p.y, in.maxY());
    spot.turf = in.turfAt(tx + 1, ty + 1, int(p.z));
    spot.stepX = p.x - 1 - float(tx) * tileSize(in) - slotNum(in, mover, "bound_x");
    spot.stepY = p.y - 1 - float(ty) * tileSize(in) - slotNum(in, mover, "bound_y");
    spot.offMap = spot.stepX + slotNum(in, mover, "bound_x") < 0 || spot.stepY + slotNum(in, mover, "bound_y") < 0 ||
                  p.x - 1 + slotNum(in, mover, "bound_width") > float(in.maxX()) * tileSize(in) ||
                  p.y - 1 + slotNum(in, mover, "bound_height") > float(in.maxY()) * tileSize(in);
    return true;
}

void putSteps(Interp& in, Atom* a, const PixelSpot& spot) {
    auto put = [&](const char* n, float v) {
        const uint16_t s = a->type()->slotOf(in.heap.strings().find(n));
        if (s != ObjType::kNoSlot && numOf(a->get(s)) != v) a->set(s, Value::number(v));
    };
    put("step_x", spot.stepX);
    put("step_y", spot.stepY);
    in.boxChanged(a);
}

}  // namespace within::vm
