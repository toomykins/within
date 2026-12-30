// The built-in value types that are datums of a compiled type: /matrix, /image, /sound, /regex, /icon,
// /savefile, /database, /generator. Their vars are ordinary slots; their constructors and member procs are
// native.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <fstream>
#include <sstream>
#include <sys/stat.h>

#include "bigstack.h"
#include "host.h"
#include "icon.h"
#include "opcodes.h"
#include "ops.h"

namespace within::vm {

namespace {

enum BK : uint8_t {
    BK_None = 0,
    BK_Matrix,
    BK_Image,
    BK_Sound,
    BK_Icon,
    BK_Regex,
    BK_Savefile,
    BK_Database,
    BK_Query,
    BK_Generator,
    BK_Exception,
    BK_Vector,
    BK_Count
};

BK kindOfPath(const std::string& p) {
    if (p == "/matrix") return BK_Matrix;
    if (p == "/image" || p == "/mutable_appearance") return BK_Image;
    if (p == "/sound") return BK_Sound;
    if (p == "/icon") return BK_Icon;
    if (p == "/regex") return BK_Regex;
    if (p == "/savefile") return BK_Savefile;
    if (p == "/database") return BK_Database;
    if (p == "/database/query") return BK_Query;
    if (p == "/generator") return BK_Generator;
    if (p == "/exception") return BK_Exception;
    if (p == "/vector") return BK_Vector;
    return BK_None;
}

BK bkindOfType(Interp& in, int t) {
    if (t < 0 || t >= in.prog.typeCount()) return BK_None;
    TypeInfo& ti = *in.prog.types[static_cast<size_t>(t)];
    if (ti.bkind != 0xff) return static_cast<BK>(ti.bkind);
    BK k = BK_None;
    for (int c = t; c >= 0 && k == BK_None; c = in.prog.types[static_cast<size_t>(c)]->parent)
        k = kindOfPath(in.prog.types[static_cast<size_t>(c)]->path);
    ti.bkind = k;
    return k;
}

const DmString* nameOf(Interp& in, const char* n) {
    if (const DmString* s = in.heap.strings().find(n)) return s;
    return in.heap.strings().pinEngine(n);
}

Value getv(Interp& in, const Value& obj, const char* name) {
    Datum* d = obj.datum();
    uint16_t s = d->type()->slotOf(nameOf(in, name));
    return s == ObjType::kNoSlot ? Value() : d->get(s);
}
void setv(Interp& in, const Value& obj, const char* name, Value v) {
    Datum* d = obj.datum();
    uint16_t s = d->type()->slotOf(nameOf(in, name));
    if (s != ObjType::kNoSlot) d->set(s, std::move(v));
}

}  // namespace

// The same as DM's assignment of a visual var stores it.
void setVisual(Interp& in, const Value& obj, const char* name, Value v) {
    if (in.storeVisual(obj.datum(), nameOf(in, name), v)) setv(in, obj, name, std::move(v));
}

namespace {

// ---- matrix --------------------------------------------------------------------------------------

}  // namespace

Aff affOf(Interp& in, const Value& m) {
    static const char* nm[6] = {"a", "b", "c", "d", "e", "f"};
    Aff c{};
    for (int k = 0; k < 6; ++k) c[static_cast<size_t>(k)] = numOf(getv(in, m, nm[k]));
    return c;
}

namespace {
void setAff(Interp& in, const Value& m, const Aff& c) {
    static const char* nm[6] = {"a", "b", "c", "d", "e", "f"};
    for (int k = 0; k < 6; ++k) setv(in, m, nm[k], Value::number(c[static_cast<size_t>(k)]));
}
void sinCosDeg(double deg, float& s, float& c) {
    double n = std::fmod(deg, 360.0);
    if (n < 0) n += 360;
    if (n == 0 || n == 360) {
        s = 0;
        c = 1;
    } else if (n == 90) {
        s = 1;
        c = 0;
    } else if (n == 180) {
        s = 0;
        c = -1;
    } else if (n == 270) {
        s = -1;
        c = 0;
    } else {
        double r = n * M_PI / 180;
        s = static_cast<float>(std::sin(r));
        c = static_cast<float>(std::cos(r));
    }
}
Aff matTurn(const Aff& c, double deg) {
    float s, co;
    sinCosDeg(deg, s, co);
    return {co * c[0] + s * c[3],  co * c[1] + s * c[4],  co * c[2] + s * c[5],
            -s * c[0] + co * c[3], -s * c[1] + co * c[4], -s * c[2] + co * c[5]};
}
Aff matMul(const Aff& m, const Aff& o) {
    return {o[0] * m[0] + o[1] * m[3], o[0] * m[1] + o[1] * m[4], o[0] * m[2] + o[1] * m[5] + o[2],
            o[3] * m[0] + o[4] * m[3], o[3] * m[1] + o[4] * m[4], o[3] * m[2] + o[4] * m[5] + o[5]};
}
}  // namespace

bool isMatrix(Interp& in, const Value& v) {
    return v.isHeap() && v.tag() != Tag::String && v.tag() != Tag::List && bkindOfType(in, in.typeOf(v)) == BK_Matrix;
}

namespace {

bool matrixInvert(const Aff& c, Aff& out) {
    float det = c[0] * c[4] - c[1] * c[3];
    if (det == 0) return false;
    out = {c[4] / det,  -c[1] / det, (c[1] * c[5] - c[2] * c[4]) / det,
           -c[3] / det, c[0] / det,  (c[2] * c[3] - c[0] * c[5]) / det};
    return true;
}

// Part of the way from one matrix to another. Each is taken as a rotation of what is left once the rotation is undone;
// the angle goes the short way round, the rest and the offset number by number. Half a turn apart, all of it goes
// number by number.
Aff matBlend(const Aff& a, const Aff& b, float t) {
    auto angle = [](const Aff& m) {
        const double y = std::atan2(double(m[1]), double(m[4])), x = std::atan2(-double(m[3]), double(m[0]));
        return std::fabs(y) <= std::fabs(x) ? y : x;
    };
    using Lin = std::array<double, 4>;
    auto turned = [](const Lin& m, double by) -> Lin {
        const double s = std::sin(by), c = std::cos(by);
        return {c * m[0] + s * m[2], c * m[1] + s * m[3], -s * m[0] + c * m[2], -s * m[1] + c * m[3]};
    };
    double from = angle(a), to = angle(b), by = to - from;
    if (by > M_PI) by -= 2 * M_PI;
    if (by < -M_PI) by += 2 * M_PI;
    if (std::fabs(std::fabs(by) - M_PI) < 1e-6) from = to = by = 0;
    const Lin p = turned({a[0], a[1], a[3], a[4]}, -from), q = turned({b[0], b[1], b[3], b[4]}, -to);
    Lin m{};
    for (size_t k = 0; k < 4; ++k) m[k] = p[k] + (q[k] - p[k]) * t;
    m = turned(m, float(float(from) + float(by) * t));
    return {float(m[0]), float(m[1]), a[2] + (b[2] - a[2]) * t, float(m[2]), float(m[3]), a[5] + (b[5] - a[5]) * t};
}

Status matrixMethod(Interp& in, Frame& f, const Value& recv, const std::string& name, std::vector<Value>& args,
                    Value& out, bool& handled) {
    handled = true;
    out = recv;  // every /matrix mutator returns its receiver
    Aff c = affOf(in, recv);
    auto arg = [&](size_t i, float def) { return i < args.size() && !args[i].isNull() ? numOf(args[i]) : def; };
    if (name == "Scale") {
        float x = arg(0, 0), y = arg(1, x);
        setAff(in, recv, {c[0] * x, c[1] * x, c[2] * x, c[3] * y, c[4] * y, c[5] * y});
    } else if (name == "Translate") {
        float x = arg(0, 0), y = arg(1, x);
        c[2] += x;
        c[5] += y;
        setAff(in, recv, c);
    } else if (name == "Turn") {
        setAff(in, recv, matTurn(c, arg(0, 0)));
    } else if (name == "Multiply") {
        if (!args.empty()) {
            if (isMatrix(in, args[0]))
                c = matMul(c, affOf(in, args[0]));
            else if (!args[0].isNull())
                for (float& x : c) x *= numOf(args[0]);
            setAff(in, recv, c);
        }
    } else if (name == "Add" || name == "Subtract") {
        Aff o{1, 0, 0, 0, 1, 0};  // null is the identity
        if (args.empty() || (!args[0].isNull() && !isMatrix(in, args[0]))) return in.raise(f, "Invalid matrix");
        if (!args[0].isNull()) o = affOf(in, args[0]);
        float sg = name == "Add" ? 1.0f : -1.0f;
        for (size_t k = 0; k < 6; ++k) c[k] += sg * o[k];
        setAff(in, recv, c);
    } else if (name == "Invert") {
        Aff r;
        if (!matrixInvert(c, r)) return in.raise(f, "Invalid matrix");
        setAff(in, recv, r);
    } else if (name == "Interpolate") {
        if (args.empty() || !isMatrix(in, args[0])) return in.raise(f, "Invalid matrix");
        Value r = in.instantiate(in.typeOf(recv));
        setAff(in, r, matBlend(c, affOf(in, args[0]), arg(1, 0)));
        out = r;
    } else {
        handled = false;
    }
    return Status::Ok;
}

// ---- image ---------------------------------------------------------------------------------------

const char* const kImageSlots[9] = {"icon",    "loc",     "icon_state", "layer",  "dir",
                                    "pixel_x", "pixel_y", "pixel_z",    "pixel_w"};
const char* const kAppearanceVars[] = {"name",
                                       "text",
                                       "desc",
                                       "suffix",
                                       "gender",
                                       "icon",
                                       "icon_state",
                                       "layer",
                                       "plane",
                                       "pixel_x",
                                       "pixel_y",
                                       "pixel_w",
                                       "pixel_z",
                                       "icon_w",
                                       "icon_z",
                                       "alpha",
                                       "color",
                                       "maptext",
                                       "maptext_width",
                                       "maptext_height",
                                       "maptext_x",
                                       "maptext_y",
                                       "invisibility",
                                       "mouse_opacity",
                                       "mouse_over_pointer",
                                       "mouse_drag_pointer",
                                       "mouse_drop_pointer",
                                       "mouse_drop_zone",
                                       "glide_size",
                                       "animate_movement",
                                       "blend_mode",
                                       "appearance_flags",
                                       "opacity",
                                       "luminosity",
                                       "infra_luminosity",
                                       "render_target",
                                       "render_source",
                                       "vis_flags",
                                       "override",
                                       "transform",
                                       "overlays",
                                       "underlays",
                                       "filters"};
// Also part of it, but `.appearance =` only carries them from or onto a mutable_appearance: an atom or image keeps its
// own otherwise (an image still takes screen_loc).
const char* const kAppearanceOwnVars[] = {"dir", "density", "verbs", "screen_loc"};

}  // namespace

void imageDefaults(Interp& in, const Value& o) {
    setv(in, o, "name", Value());
    setv(in, o, "layer", Value::number(-1));
    setv(in, o, "dir", Value::number(2));
    setv(in, o, "alpha", Value::number(255));
    for (const char* n : {"pixel_x", "pixel_y", "pixel_z", "pixel_w", "invisibility", "blend_mode", "appearance_flags"})
        setv(in, o, n, Value::number(0));
    setv(in, o, "plane", Value::number(-32767));
    setv(in, o, "mouse_opacity", Value::number(1));
}

// One appearance var onto a datum that has it: a list var takes a copy of the elements into the datum's own list (made
// only when there is something to hold), a transform a copy of the matrix.
void putAppearanceVar(Interp& in, Datum* d, const DmString* name, const Value& v) {
    uint16_t s = d->type()->slotOf(name);
    if (s == ObjType::kNoSlot) return;
    if (in.isLazyListName(name)) {
        const Value& have = d->peek(s);              // a shared list stays shared while it is only looked at
        if (!v.isList() || v.list()->size() == 0) {  // an empty list and a list never made read the same
            if (have.isList() && have.list()->id() == 0)
                d->set(s, Value());
            else if (have.isList())
                have.list()->resize(0);
            return;
        }
        if (have.isList() && have.list()->size() == v.list()->size() &&
            std::equal(v.list()->begin(), v.list()->end(), have.list()->begin(),
                       [](const Value& a, const Value& b) { return a.bits() == b.bits(); }))
            return;  // already holds these (or is the list itself)
        if (name == in.prog.nm.overlays || name == in.prog.nm.underlays) {
            // Nothing holds a reference to the atom's list until DM reads it, so until then it can share the contents
            // with every other atom wearing them.
            if (!have.isList() || have.list()->id() == 0)
                if (uint32_t sid = in.heap.shareList(*v.list())) {
                    d->setSharedList(s, sid);
                    return;
                }
        }
        Value cur = in.lazyList(d, s, name);
        std::vector<Value> items(v.list()->begin(), v.list()->end());
        if (name == in.prog.nm.filters) {
            items = in.filterCopies(v.list(), cur.list()->role() == List::kFilters ? cur.list() : nullptr);
            if (cur.list()->role() != List::kFilters) d->set(s, cur = in.heap.newList());  // never the source's own
        }
        cur.list()->resize(0);
        for (Value& e : items) cur.list()->append(std::move(e));
        return;
    }
    if (name == in.prog.nm.transform) {
        if (v.isNull() && d->get(s).isNull()) return;
        d->set(s, v.isNull() ? Value() : in.transformCopy(v));
        return;
    }
    if (d->get(s).bits() == v.bits()) return;  // a var never written stays unwritten (a datum's bag holds only those)
    d->set(s, v);
}

// The vars of an appearance, the shared ones first.
const std::vector<const DmString*>& lookVarNames(Interp& in) {
    std::vector<const DmString*>& names = in.appearanceVarNames;
    if (names.empty()) {
        for (const char* n : kAppearanceVars) names.push_back(nameOf(in, n));
        for (const char* n : kAppearanceOwnVars) names.push_back(nameOf(in, n));
    }
    return names;
}

namespace {
// The appearance var n of src (a datum or a type); false when src does not carry it.
bool appearanceVarOf(Interp& in, const Value& src, const DmString* name, Value* out) {
    if (src.tag() == Tag::DatumType) {
        int t = static_cast<int>(src.immediateId());
        if (t < 0 || t >= in.prog.typeCount()) return false;
        const TypeInfo& ti = *in.prog.types[static_cast<size_t>(t)];
        uint16_t s = ti.ot->slotOf(name);
        if (s == ObjType::kNoSlot) return false;
        *out = ti.namedAt(s);
        return true;
    }
    Datum* sd = src.datum();
    uint16_t s = sd->type()->slotOf(name);
    if (s == ObjType::kNoSlot) return false;
    *out = sd->peek(s);
    return true;
}

}  // namespace

// What New() of an /image gets: the arguments in the order of image()'s own, all nine when they came as a list.
Status imageNewArgs(Interp& in, Frame& f, const std::vector<Value>& pos,
                    const std::vector<std::pair<std::string, Value>>& named, bool listed, std::vector<Value>& args) {
    args = pos;
    // image(icon, "state") moves the state to its place; the icon stays in the one it left.
    if (args.size() > 1 && args[1].isString() &&
        std::none_of(named.begin(), named.end(), [](const auto& n) { return n.first == "loc"; }))
        args.insert(args.begin() + 1, args[0]);
    if (!listed) return Status::Ok;
    args.resize(std::max(args.size(), std::size(kImageSlots)));
    for (const auto& [n, v] : named) {
        const auto at = std::find(std::begin(kImageSlots), std::end(kImageSlots), std::string_view(n));
        if (at == std::end(kImageSlots)) return in.raise(f, "bad arg name '%s'", n.c_str());
        args[size_t(at - std::begin(kImageSlots))] = v;
    }
    return Status::Ok;
}

bool isMutableAppearance(Interp& in, const Datum* d) { return in.prog.types[d->vmFlags]->visFamily == kVisMutable; }

namespace {

void copyAppearanceVars(Interp& in, Datum* d, const Value& src, bool own, bool screenLoc, bool settle) {
    constexpr size_t kShared = std::size(kAppearanceVars), kOwn = std::size(kAppearanceOwnVars);
    const std::vector<const DmString*>& names = lookVarNames(in);
    const auto takes = [&](size_t i) {
        return i < kShared || own || (screenLoc && i == kShared + kOwn - 1);  // the last own var is screen_loc
    };
    if (src.tag() == Tag::DatumType) {
        Value v;
        for (size_t i = 0; i < kShared + kOwn; ++i)
            if (takes(i) && appearanceVarOf(in, src, names[i], &v)) putAppearanceVar(in, d, names[i], v);
    } else {
        if (isMutableAppearance(in, src.datum())) in.settleParts(src.datum());
        const ObjType *from = src.datum()->type(), *to = d->type();
        Interp::LookPair& p = in.lookPairs[{from, to}];
        if (p.slots.empty() || p.fromCount != from->slotCount() || p.toCount != to->slotCount()) {
            p.fromCount = from->slotCount(), p.toCount = to->slotCount();
            p.slots.clear();
            for (const DmString* n : names)
                p.slots.push_back({from->slotOf(n), to->slotOf(n), !in.isLazyListName(n) && n != in.prog.nm.transform});
        }
        for (size_t i = 0; i < kShared + kOwn; ++i) {
            const auto& s = p.slots[i];
            if (s.from == ObjType::kNoSlot || s.to == ObjType::kNoSlot || !takes(i)) continue;
            const Value v = src.datum()->peek(s.from);
            if (!s.plain)
                putAppearanceVar(in, d, names[i], v);
            else if (d->peek(s.to).bits() != v.bits())
                d->set(s.to, v);
        }
    }
    // Without the facing itself: the thing keeps its own dir, and takes the source's word on whether that was set.
    d->setDirState(src.tag() == Tag::DatumType ? 0 : src.datum()->dirState());
    // A mutable_appearance keeps what it was given; what takes its look keeps the settled form.
    if (!settle) return;
    for (const char* n : {"maptext_width", "maptext_height"})
        if (const uint16_t s = d->type()->slotOf(nameOf(in, n)); s != ObjType::kNoSlot)
            if (const Value& w = d->peek(s); w.isNumber() && w.num() == 0) d->set(s, Value::number(32));
    const uint16_t cs = d->type()->slotOf(in.prog.nm.color);
    if (cs == ObjType::kNoSlot || !d->peek(cs).isList()) return;
    Value c = d->peek(cs);
    if (c.list()->role() == List::kColorMatrix) return;
    in.settleColor(d, c);
    d->set(cs, std::move(c));
}

}  // namespace

// What image(src) and mutable_appearance(src) copy, and from whose compiled appearance. src is an atom or datum,
// another image, or a type.
void copyAppearanceSource(Interp& in, const Value& obj, const Value& src) {
    int t = src.tag() == Tag::DatumType ? static_cast<int>(src.immediateId()) : in.appearanceSourceType(src);
    if (t < 0 || t >= in.prog.typeCount()) return;
    copyAppearanceVars(in, obj.datum(), src, true, true, !isMutableAppearance(in, obj.datum()));
    bool text = src.tag() != Tag::DatumType && src.datum()->vmAux == Interp::kTextAppearance;
    obj.datum()->vmAux = text ? Interp::kTextAppearance : static_cast<uint32_t>(t) + 1;
}

// An argument image() and mutable_appearance() copy an appearance from: a type, an atom, or another image. Any other
// datum (an /icon) is the icon.
bool isAppearanceSource(Interp& in, const Value& v) {
    if (v.tag() == Tag::DatumType) return true;
    if (!v.isHeap() || v.isString() || v.isList()) return false;
    const Datum* d = v.datum();
    return d->tag() == Tag::Image || in.prog.types[d->vmFlags]->atomRooted;
}

int Interp::appearanceSourceType(const Value& v) const {
    if (!v.isHeap() || v.isString() || v.isList()) return -1;
    const Datum* d = v.datum();
    if (d->vmAux != 0 && d->vmAux != kTextAppearance) return static_cast<int>(d->vmAux - 1);
    return static_cast<int>(d->vmFlags);
}

bool Interp::textAppearance(const Value& v) const {
    return v.isHeap() && !v.isString() && !v.isList() && v.datum()->vmAux == kTextAppearance;
}

Value transformStored(Interp& in, const Value& v) {
    if (isMatrix(in, v)) return in.transformCopy(v);
    if (!v.isList() || v.list()->size() != 6) return Value();
    Aff c;
    for (uint32_t k = 0; k < 6; ++k) c[k] = numOf(v.list()->at(k));
    Value m = in.instantiate(in.prog.typeByPath("/matrix"));
    setAff(in, m, c);
    return m;
}

// X.appearance = src. src is an atom, image, mutable_appearance or type; a text is the appearance image(text) has, an
// /icon the one image(icon) has; anything else (null, a number, a list, a plain datum, X itself) leaves X as it was.
// dir, density, verbs, screen_loc and the compiled appearance (the mouse-proc bits, the flags) come along only from or
// onto a mutable_appearance; otherwise X keeps its own. A text leaves X with a text overlay's appearance (no flags, no
// pointers, no icon of its own).
void Interp::setAppearance(const Value& dst, const Value& src) {
    Datum* d = dst.datum();
    Value from = src;
    if (src.isString() || iconIsIcon(*this, src)) {
        from = lookOfPart(src);
    } else if (src.tag() == Tag::DatumType) {
        if (src.immediateId() >= static_cast<uint32_t>(prog.typeCount())) return;
    } else if (!isAppearanceSource(*this, src) || src.datum() == d) {
        return;
    }
    bool own =
        isMutableAppearance(*this, d) || (from.tag() != Tag::DatumType && isMutableAppearance(*this, from.datum()));
    const uint16_t ds = d->type()->slotOf(prog.nm.dir);
    const Value faced = ds == ObjType::kNoSlot ? Value() : d->peek(ds);
    copyAppearanceVars(*this, d, from, own, !prog.types[d->vmFlags]->atomRooted, !isMutableAppearance(*this, d));
    if (ds != ObjType::kNoSlot && !d->peek(ds).identical(faced)) d->noteDir(Datum::kDirSet);
    if (src.isString())
        d->vmAux = kTextAppearance;
    else if (own && from.tag() == Tag::DatumType)
        d->vmAux = from.immediateId() + 1;
    else if (own)
        d->vmAux = textAppearance(from) ? kTextAppearance : static_cast<uint32_t>(appearanceSourceType(from)) + 1;
}

// An argument of image(). A dir given here stays on an overlay; one assigned later does not.
static void setImageArg(Interp& in, const Value& obj, const char* name, const Value& v) {
    setVisual(in, obj, name, v);
    if (std::string_view(name) == "icon" && iconIsIcon(in, v))
        setVisual(in, obj, "mouse_drop_pointer", Value::number(0));
    if (std::string_view(name) == "dir" && numOf(v) > 0) obj.datum()->noteDir(Datum::kDirFixed);
}

// The native half of `new T(...)` and of the image()/matrix()/regex() procs: pos are the positional
// arguments, named the `name = value` ones.
Status builtinConstruct(Interp& in, Frame& f, int type, const Value& obj, const std::vector<Value>& posIn,
                        const std::vector<std::pair<std::string, Value>>& named) {
    BK k = bkindOfType(in, type);
    std::vector<Value> pos = posIn;
    switch (k) {
        case BK_Matrix: {
            // new /matrix(...) takes nothing, a matrix (whatever follows it), a list of six, or the six numbers.
            if (pos.empty() || pos[0].isNull() || (pos.size() == 1 && pos[0].isNumber() && !pos[0].num())) break;
            if (pos[0].isList()) {
                if (pos[0].list()->size() != 6) return in.raise(f, "Invalid matrix");
                const Value l = pos[0];
                pos.clear();
                for (const Value& e : *l.list()) pos.push_back(Value::number(numOf(e)));
            }
            if (isMatrix(in, pos[0])) {
                setAff(in, obj, affOf(in, pos[0]));
            } else if (pos.size() == 6) {
                static const char* nm[6] = {"a", "b", "c", "d", "e", "f"};
                for (size_t q = 0; q < 6; ++q) setv(in, obj, nm[q], pos[q]);
            } else {
                return in.raise(f, "Invalid matrix");
            }
            break;
        }
        case BK_Image: {
            if (!pos.empty())
                if (Status s = in.checkFiles(f, pos[0]); s != Status::Ok) return s;
            for (const auto& [n, v] : named)
                if (Status s = in.checkFiles(f, v); s != Status::Ok) return s;
            imageDefaults(in, obj);
            const bool isMA = in.prog.types[static_cast<size_t>(type)]->path.rfind("/mutable_appearance", 0) == 0;
            if (isMA) {
                setv(in, obj, "plane", Value::number(0));  // an image floats; a mutable_appearance starts on plane 0
                const auto part = [&](const Value& v) {
                    return v.isString() || in.prog.isResource(v) || in.isFileValue(v);
                };
                if (!pos.empty() && isAppearanceSource(in, pos[0])) {
                    copyAppearanceSource(in, obj, pos[0]);
                } else if (!pos.empty() && (part(pos[0]) || (pos[0].isHeap() && !pos[0].isList()))) {
                    // made as image(icon) is, floating
                    setImageArg(in, obj, pos[0].isString() ? "icon_state" : "icon", pos[0]);
                    setv(in, obj, "plane", Value::number(-32767));
                }
                if (pos.size() > 1 && isAppearanceSource(in, pos[1])) {
                    copyAppearanceSource(in, obj, pos[1]);
                    setImageArg(in, obj, "loc", pos[1]);
                }
                break;
            }
            bool locNamed = false;
            for (auto& [n, v] : named)
                if (n == "loc") locNamed = true;
            if (pos.size() > 1 && pos[1].isString() && !locNamed) pos.insert(pos.begin() + 1, Value());
            if (!pos.empty() && isAppearanceSource(in, pos[0])) {
                copyAppearanceSource(in, obj, pos[0]);
                pos[0] = Value();  // the source is not the icon slot
            } else if (!pos.empty() && pos[0].isString()) {
                setv(in, obj, "icon_state", pos[0]);
                pos[0] = Value();
            } else if (!pos.empty() && (pos[0].isNumber() || pos[0].isList())) {
                setv(in, obj, "plane", Value::number(0));
            }
            for (size_t q = 0; q < pos.size() && q < 9; ++q)
                if (!pos[q].isNull()) setImageArg(in, obj, kImageSlots[q], pos[q]);
            break;
        }
        case BK_Sound: {
            static const char* nm[5] = {"file", "repeat", "wait", "channel", "volume"};
            for (size_t q = 0; q < pos.size() && q < 5; ++q) setv(in, obj, nm[q], pos[q]);
            break;
        }
        case BK_Icon: return iconConstruct(in, f, obj, pos, named);
        case BK_Savefile: return saveConstruct(in, f, obj, pos);
        case BK_Database:
        case BK_Query: return dbConstruct(in, f, obj, k == BK_Query, pos);
        case BK_Exception: {
            static const char* nm[3] = {"name", "file", "line"};
            for (size_t q = 0; q < pos.size() && q < 3; ++q) setv(in, obj, nm[q], pos[q]);
            break;
        }
        case BK_Generator: return generatorConstruct(in, f, obj, pos);
        case BK_Vector: return vectorFill(in, f, obj, pos);
        case BK_Regex:
            return regexConstruct(in, f, obj, pos.empty() ? Value() : pos[0], pos.size() > 1 ? pos[1] : Value(), &pos);
        default: break;
    }
    for (auto& [n, v] : named) {
        Datum* d = obj.datum();
        uint16_t s = d->type()->slotOf(nameOf(in, n.c_str()));
        if (s == ObjType::kNoSlot || (k == BK_Image && v.isNull())) continue;
        if (k == BK_Image)
            setImageArg(in, obj, n.c_str(), v);
        else
            d->set(s, v);
    }
    return Status::Ok;
}

// /matrix on the left of + - * /: a new matrix, or the left one itself changed by a compound operator.
// Returns false when a is not a matrix.
bool matrixArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out,
                 Status& st) {
    if (!isMatrix(in, a)) return false;
    st = Status::Ok;
    Aff c = affOf(in, a);
    bool bm = isMatrix(in, b);
    if (kind == AK_MUL) {
        Value vx, vy;
        if (bm)
            c = matMul(c, affOf(in, b));
        else if (isVector(in, b) && vectorAt(in, b, 1, vx) && vectorAt(in, b, 2, vy))
            for (size_t q = 0; q < 6; ++q) c[q] *= numOf(q < 3 ? vx : vy);
        else if (!b.isNull())
            for (float& x : c) x *= numOf(b);
    } else if (kind == AK_DIV && bm) {  // by the inverse
        Aff o;
        if (!matrixInvert(affOf(in, b), o)) {
            st = in.raise(f, "Invalid matrix");
            return true;
        }
        c = matMul(c, o);
    } else if (kind == AK_DIV) {
        if (!b.isNumber() && !b.isNull()) {
            st = in.raise(f, "Invalid matrix");
            return true;
        }
        if (numOf(b) == 0) {
            st = in.raise(f, "Division by zero");
            return true;
        }
        for (float& x : c) x /= numOf(b);
    } else if (kind == AK_ADD || kind == AK_SUB) {
        if (!bm) {
            st = in.raise(f, "Invalid matrix");
            return true;
        }
        Aff o = affOf(in, b);
        for (size_t q = 0; q < 6; ++q) c[q] += kind == AK_SUB ? -o[q] : o[q];
    } else if (kind == AK_POW && b.isNumber() && b.num() == 2) {
        c = matMul(c, c);
    } else if (kind == AK_POW && b.isNumber() && b.num() == -1) {
        if (!matrixInvert(affOf(in, a), c)) {
            st = in.raise(f, "Invalid matrix");
            return true;
        }
    } else {
        return false;  // the ordinary rules, which refuse it by name
    }
    out = compound ? a : in.instantiate(in.typeOf(a));
    setAff(in, out, c);
    return true;
}

bool matrixEqual(Interp& in, const Value& a, const Value& b) {
    return isMatrix(in, a) && isMatrix(in, b) && affOf(in, a) == affOf(in, b);
}

// V * M: a point carried by the matrix.
bool transformPoint(Interp& in, const Value& m, float& x, float& y) {
    if (!isMatrix(in, m)) return false;
    const Aff c = affOf(in, m);
    const float px = x, py = y;
    x = c[0] * px + c[1] * py + c[2];
    y = c[3] * px + c[4] * py + c[5];
    return true;
}

bool matrixInterpolate(Interp& in, const Value& a, const Value& b, float t, Value& out) {
    if (!isMatrix(in, a) || !isMatrix(in, b)) return false;
    out = in.instantiate(in.typeOf(a));
    setAff(in, out, matBlend(affOf(in, a), affOf(in, b), t));
    return true;
}

// ~M.
bool matrixInverse(Interp& in, Frame& f, const Value& m, Value& out, Status& st) {
    if (!isMatrix(in, m)) return false;
    Aff r;
    st = matrixInvert(affOf(in, m), r) ? Status::Ok : in.raise(f, "Invalid matrix");
    if (st != Status::Ok) return true;
    out = in.instantiate(in.typeOf(m));
    setAff(in, out, r);
    return true;
}

// What an atom reads for a `transform` it never assigned: a fresh identity matrix (null when the program declares
// no /matrix).
Value identityMatrix(Interp& in) {
    int t = in.prog.typeByPath("/matrix");
    if (t < 0) return Value();
    Value m = in.instantiate(t);
    setAff(in, m, {1, 0, 0, 0, 1, 0});
    return m;
}

// A colour operand of an icon operator: #rgb, #rrggbb, #rgba or #rrggbbaa.
bool hexColour(const DmString* s) {
    std::string_view v = s->view();
    if (v.empty() || v[0] != '#') return false;
    size_t n = v.size() - 1;
    if (n != 3 && n != 4 && n != 6 && n != 8) return false;
    for (size_t i = 1; i < v.size(); ++i)
        if (!std::isxdigit(static_cast<unsigned char>(v[i]))) return false;
    return true;
}

// An icon operator on the left of + - * / & |: an /icon object or an icon file. The compound form of an object works
// on the receiver; every other form makes a new nameless icon (a file is a value, so `file += colour` is a new icon).
// There are no pixels, so the blend itself changes nothing; what is kept is the operator's own contract: which
// operands it accepts and which it faults on (`bad icon operation`).
bool iconArith(Interp& in, Frame& f, int kind, bool compound, const Value& a, const Value& b, Value& out, Status& st) {
    if (kind != AK_ADD && kind != AK_SUB && kind != AK_MUL && kind != AK_DIV && kind != AK_AND && kind != AK_OR)
        return false;
    const bool res = static_cast<uint8_t>(a.tag()) == Program::kResourceTag;
    if (!res && (!a.isHeap() || a.isString() || a.isList() || bkindOfType(in, in.typeOf(a)) != BK_Icon)) return false;
    st = Status::Ok;
    if (kind == AK_DIV) {
        if (!b.isNumber()) {
            st = in.raiseText(
                f, "Undefined operation: " + in.dmOperand(a) + (compound ? " /= " : " / ") + in.dmOperand(b));
            return true;
        }
        if (b.num() == 0) {
            st = in.raise(f, "Division by zero");
            return true;
        }
    }
    bool ok;
    if (res && !in.prog.resourceIsIcon(a.immediateId()))
        ok = false;
    else if (b.isNumber())
        ok = kind == AK_MUL || kind == AK_DIV;
    else if (b.isString())
        ok = hexColour(b.str()) || b.str()->view().find('.') != std::string_view::npos;
    else if (static_cast<uint8_t>(b.tag()) == Program::kResourceTag)
        ok = in.prog.resourceIsIcon(b.immediateId());
    else
        ok = b.isHeap() && !b.isList() && bkindOfType(in, in.typeOf(b)) == BK_Icon;
    if (!ok) {
        st = in.raise(f, "bad icon operation");
        return true;
    }
    if (res) {
        out = Value::immediate(Tag(Program::kResourceTag), in.prog.newIconCache());
        return true;
    }
    if (compound) {
        out = a;
        return true;
    }
    out = in.instantiate(in.typeOf(a));
    setv(in, out, "icon", getv(in, a, "icon"));
    return true;
}

bool isRegexValue(Interp& in, const Value& v) {
    return v.isHeap() && v.tag() != Tag::String && v.tag() != Tag::List && bkindOfType(in, in.typeOf(v)) == BK_Regex;
}

bool isBuiltinType(Interp& in, int type) { return type == in.prog.saveType || bkindOfType(in, type) != BK_None; }

// The client's native procs. MeasureText asks the player's client and the proc waits for the answer: "[w]x[h]", or null
// when the client cannot measure it. An empty text is null without asking.
static Status clientMethod(Interp& in, const Value& recv, std::string_view name, std::vector<Value>& args, Value& out,
                           bool& handled) {
    if (name == "IsByondMember" || name == "CheckPassport") {
        out = Value::number(0);
        handled = true;
        return Status::Ok;
    }
    if (name != "MeasureText") return Status::Ok;
    handled = true;
    auto text = [&](size_t k) { return k < args.size() && !args[k].isNull() ? in.toText(args[k]) : std::string(); };
    std::string body = text(0);
    if (body.empty()) return Status::Ok;
    uint16_t width = 0;
    if (args.size() >= 3 && args[2].isNumber() && args[2].num() > 0)
        width = static_cast<uint16_t>(std::min(args[2].num(), 65535.0f));
    uint32_t tk = in.host && in.curTask ? in.host->askMeasureText(recv, body, text(1), width) : 0;
    if (!tk) return Status::Ok;
    in.curTask->ticket = tk;
    in.curTask->nativeWait = true;
    in.sleepTask(in.curTask, 1);
    return Status::Yield;
}

// The list world.Export returns for an http(s) address that gave no answer.
static Value failedFetch(Interp& in) {
    Value l = makeList(in);
    Value st = in.str("STATUS");
    l.list()->append(st);
    l.list()->assocSet(st, in.str("0 (null)"));
    Value ct = in.str("CONTENT");
    l.list()->append(ct);
    l.list()->assocSet(ct, Value());
    return l;
}

// STATUS, then the header lines, then CONTENT.
Value Interp::exportResult(const NetReply& r) {
    switch (r.kind) {
        case NetReply::TopicText: return str(r.text);
        case NetReply::TopicNum: return Value::number(float(r.num));
        case NetReply::TopicNull: return Value();
        case NetReply::Failed: return failedFetch(*this);
        case NetReply::Http: break;
    }
    Value l = makeList(*this);
    auto put = [&](const std::string& k, Value v) {
        Value key = str(k);
        l.list()->append(key);
        l.list()->assocSet(key, std::move(v));
    };
    put("STATUS", str(std::to_string(r.status) + " (null)"));
    std::unordered_map<std::string, int> seen;
    for (size_t h = r.hops.size(); h-- > 0;)
        for (size_t k = r.hops[h].size(); k-- > 0;) {
            const auto& kv = r.hops[h][k];
            int n = seen[kv.first]++;
            put(n ? kv.first + std::to_string(321 + n) : kv.first, str(kv.second));
        }
    put("CONTENT", r.bodyPath.empty() ? Value() : fileValue(r.bodyPath));
    return l;
}

Status builtinMethod(Interp& in, Frame& f, const Value& recv, const DmString* nameS, std::vector<Value>& args,
                     Value& out, bool& handled) {
    handled = false;
    if (recv.tag() == Tag::World) {
        // The world's own procs. Nothing is profiled, fetched or reconfigured: each answers what it would with nothing
        // to report.
        std::string wn(nameS->view());
        if (wn == "Export") {
            std::string addr = !args.empty() && args[0].isString() ? std::string(args[0].str()->view()) : std::string();
            std::string low = addr.substr(0, 8);
            for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
            auto starts = [&](const char* p) { return low.compare(0, std::strlen(p), p) == 0; };
            bool hostPort = false;
            if (size_t c = addr.rfind(':');
                c != std::string::npos && c > 0 && c + 1 < addr.size() && addr.find(' ') == std::string::npos) {
                hostPort = true;
                for (size_t k = c + 1; k < addr.size(); ++k)
                    hostPort = hostPort && std::isdigit(static_cast<unsigned char>(addr[k]));
            }
            bool reaches = true;  // the shapes that attempt a connection or a lookup give the other tasks a turn
            bool isHttp = starts("http://") || starts("https://");
            bool isTopic = starts("byond://") || hostPort;
            bool noPort = false;
            if (isTopic && starts("byond://")) {
                size_t e = addr.find_first_of(":/?", 8);
                noPort = e == std::string::npos || addr[e] != ':';
                if (noPort) in.logLine("");
            }
            if (in.net && in.curTask && (isHttp || (isTopic && !noPort))) {
                NetRequest rq;
                if (isHttp) {
                    rq.url = addr;
                } else {
                    rq.topic = true;
                    size_t at = starts("byond://") ? 8 : 0;
                    size_t hostEnd = addr.find_first_of(":/?", at);
                    rq.host = addr.substr(at, hostEnd == std::string::npos ? std::string::npos : hostEnd - at);
                    // The port is what follows the colon; whatever comes after it is the topic text as given.
                    size_t k = hostEnd + 1;
                    uint32_t port = 0;
                    for (; k < addr.size() && std::isdigit(static_cast<unsigned char>(addr[k])); ++k)
                        port = std::min<uint32_t>(port * 10 + uint32_t(addr[k] - '0'), 99999);
                    rq.port = port > 0 && port < 65536 ? uint16_t(port) : 0;
                    rq.query = addr.substr(k);
                    if (!rq.query.empty() && rq.query[0] == '?') rq.query.erase(0, 1);
                }
                if (uint32_t id = in.net->start(rq)) {
                    in.curTask->netId = id;
                    in.curTask->netWait = true;
                    in.sleepTask(in.curTask, 0);
                    handled = true;
                    return Status::Yield;
                }
            }
            if (isHttp) {
                out = failedFetch(in);
            } else if (isTopic) {
                out = Value();
            } else {
                reaches = addr.find("://") == std::string::npos && !addr.empty();
                in.logLine(reaches ? "There is no registered information for '" + addr + "'."
                                   : "Invalid network address in transmission (" + addr + ")");
                out = Value();
            }
            handled = true;
            if (reaches && in.curTask) {
                f.push(std::move(out));
                in.sleepTask(in.curTask, 0);
                return Status::Yield;
            }
        } else if (wn == "Reboot") {
            in.rebootDefault();
        } else if (wn == "GetConfig") {
            std::string set =
                !args.empty() && args[0].isString() ? std::string(args[0].str()->view()) : std::string("\x01");
            bool keyed = args.size() >= 2 && !args[1].isNull();
            if (set == "env") {
                const char* e =
                    keyed && args[1].isString() ? std::getenv(std::string(args[1].str()->view()).c_str()) : nullptr;
                out = e ? in.str(e) : Value();
            } else if (set == "admin" || set == "keyban" || set == "ipban" || set == "ban") {
                out = !keyed && set != "ban" ? in.heap.newList() : Value();
            } else {
                return in.raise(f, "bad config set");
            }
            handled = true;
        } else if (wn == "Profile" || wn == "SetConfig" || wn == "OpenPort" || wn == "Repop" || wn == "Error" ||
                   wn == "IsBanned" || wn == "Topic") {
            out = Value();
            handled = true;
        }
        return Status::Ok;
    }
    if (recv.tag() == Tag::Client) return clientMethod(in, recv, nameS->view(), args, out, handled);
    if (!recv.isHeap() || recv.isString() || recv.isList()) return Status::Ok;
    if (isPixloc(in, recv)) return pixlocMethod(in, f, recv, nameS->view(), args, out, handled);
    BK k = bkindOfType(in, in.typeOf(recv));
    if (k == BK_None) return Status::Ok;
    std::string name(nameS->view());
    switch (k) {
        case BK_Matrix: return matrixMethod(in, f, recv, name, args, out, handled);
        case BK_Vector: return vectorMethod(in, f, recv, name, args, out, handled);
        case BK_Regex: return regexMethod(in, f, recv, name, args, out, handled);
        case BK_Icon: return iconMethod(in, f, recv, name, args, out, handled);
        case BK_Database:
        case BK_Query: return dbMethod(in, f, recv, k == BK_Query, name, args, out, handled);
        case BK_Savefile: return saveMethod(in, f, recv, std::string(name), args, out, handled);
        case BK_Generator: return generatorMethod(in, f, recv, name, args, out, handled);
        default: return Status::Ok;
    }
}

// turn(matrix, angle) is a new matrix; turn(icon, angle) is the icon itself (no pixels to turn).
bool turnValue(Interp& in, Frame&, const Value& d, float angle, Value& out) {
    if (!d.isHeap() || d.isString() || d.isList()) return false;
    BK k = bkindOfType(in, in.typeOf(d));
    if (k == BK_Matrix) {
        out = in.instantiate(in.typeOf(d));
        setAff(in, out, matTurn(affOf(in, d), angle));
        return true;
    }
    if (k == BK_Icon) return iconTurn(in, d, angle, out);
    return false;
}

bool fileExists(const std::string& path) {
    struct stat st;
    return !path.empty() && ::stat(path.c_str(), &st) == 0;
}
bool readFileText(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return true;
}

const std::vector<int>& Interp::typeKids(int t) {
    if (typeKids_.empty()) {
        typeKids_.assign(static_cast<size_t>(prog.typeCount()), {});
        for (int c = 0; c < prog.typeCount(); ++c) {
            int p = prog.types[static_cast<size_t>(c)]->parent;
            if (p >= 0) typeKids_[static_cast<size_t>(p)].push_back(c);
        }
    }
    return typeKids_[static_cast<size_t>(t)];
}

namespace {

// matrix([source,] operands..., MATRIX_*). MATRIX_MODIFY puts the result in the source and answers that; for a null
// source or operand matrix the identity stands in.
Status matrixOp(Interp& in, Frame& f, const std::vector<Value>& pos, Value& out) {
    enum { kCopy, kMultiply, kAdd, kSubtract, kInvert, kRotate, kScale, kTranslate, kInterpolate };
    const bool named = pos.back().isNumber();
    const int flag = named ? toI32(pos.back().num()) : 0, op = flag & ~(128 | 64);
    const bool modify = flag & 128;
    auto wrong = [&] { return in.raise(f, "Wrong number of arguments in matrix operation"); };
    auto invalid = [&] { return in.raise(f, "Invalid matrix"); };
    auto operand = [&](const Value& v, Aff& m) {
        if (v.isNull()) m = {1, 0, 0, 0, 1, 0};
        if (isMatrix(in, v)) m = affOf(in, v);
        return v.isNull() || isMatrix(in, v);
    };
    if (modify && !isMatrix(in, pos[0])) return invalid();
    if (!named || op < 0 || op > kInterpolate) return modify ? invalid() : in.raise(f, "Unknown matrix operation");
    const size_t n = pos.size() - 1;  // without the operation
    if (n == 0) {
        if (flag & 64) return in.raise(f, "Unknown matrix operation");
        if (op == kCopy || op == kRotate) return invalid();
        if (op != kScale && op != kTranslate) return wrong();
        out = in.instantiate(in.prog.typeByPath("/matrix"));
        setAff(in, out, op == kScale ? Aff{} : Aff{1, 0, 0, 0, 1, 0});
        return Status::Ok;
    }
    Aff m{1, 0, 0, 0, 1, 0}, o{};
    // Rotate, scale and translate may leave the source out.
    const bool shift = op == kRotate || op == kScale || op == kTranslate;
    const bool from = shift ? (modify || (op == kRotate ? n > 1 : !pos[0].isNumber())) : true;
    const std::vector<Value> v(pos.begin() + (from ? 1 : 0), pos.end() - 1);
    const float x = v.empty() ? 0.0f : numOf(v[0]), y = v.size() > 1 ? numOf(v[1]) : x;
    switch (op) {
        case kCopy:
            if (!operand(pos[0], m) || (modify && (v.empty() || !operand(v[0], m)))) return invalid();
            break;
        case kMultiply:
            if (v.empty()) return wrong();
            if (!operand(pos[0], m)) return invalid();
            if (v.size() > 1) return wrong();
            if (operand(v[0], o))
                m = matMul(m, o);
            else
                for (float& c : m) c *= x;
            break;
        case kAdd:
        case kSubtract:
            if (v.empty()) return wrong();
            if (!operand(pos[0], m) || !operand(v[0], o)) return invalid();
            for (size_t q = 0; q < 6; ++q) m[q] += op == kAdd ? o[q] : -o[q];
            break;
        case kInvert:
            if (!v.empty()) return wrong();
            if (!operand(pos[0], o) || !matrixInvert(o, m)) return invalid();
            break;
        case kInterpolate:
            if (v.size() != 2) return wrong();
            if (!operand(pos[0], m) || !operand(v[0], o)) return invalid();
            m = matBlend(m, o, y);
            break;
        default:
            if (op == kRotate ? v.size() != 1 : v.size() > 2) return wrong();
            if (from && !operand(pos[0], m)) return invalid();
            if (op == kRotate)
                m = matTurn(m, x);
            else if (op == kScale)
                m = {m[0] * x, m[1] * x, m[2] * x, m[3] * y, m[4] * y, m[5] * y};
            else
                m[2] += x, m[5] += y;
    }
    out = modify ? pos[0] : in.instantiate(in.prog.typeByPath("/matrix"));
    setAff(in, out, m);
    return Status::Ok;
}

// matrix(...), image(...) and regex(...) as procs: a new object of that type.
template <const char* const* Path>
Status opMakeN(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    std::vector<Value> a(n);
    for (uint32_t k = n; k-- > 0;) a[k] = f.pop();
    int t = in.prog.typeByPath(*Path);
    if (t < 0) return in.defect(f, "type %s is not in the program", *Path);
    if (std::string_view(*Path) == "/matrix" && (n > 1 || (n == 1 && a[0].isNumber()))) {
        const bool six = n == 6 && std::all_of(a.begin(), a.end(), [](const Value& v) { return v.isNumber(); });
        if (!six) {
            Value made;
            if (Status st = matrixOp(in, f, a, made); st != Status::Ok) return st;
            f.push(std::move(made));
            return Status::Ok;
        }
    }
    Value obj = in.instantiate(t);
    Status s = builtinConstruct(in, f, t, obj, a, {});
    if (s != Status::Ok) return s;
    f.push(std::move(obj));
    return Status::Ok;
}
Status opPixloc(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    std::vector<Value> a(n);
    for (uint32_t k = n; k-- > 0;) a[k] = f.pop();
    Value obj;
    Status s = pixlocConstruct(in, f, a, obj);
    if (s != Status::Ok) return s;
    f.push(std::move(obj));
    return Status::Ok;
}
// vector(x, y[, z]), vector(list) and vector(vector) (vector.cpp).
Status opVector(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    std::vector<Value> a(n);
    for (uint32_t k = n; k-- > 0;) a[k] = f.pop();
    Value obj;
    Status s = vectorConstruct(in, f, a, obj);
    if (s != Status::Ok) return s;
    f.push(std::move(obj));
    return Status::Ok;
}
const char* const kPathMatrix = "/matrix";
const char* const kPathRegex = "/regex";

Status opRegex(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    std::vector<Value> a(n);
    for (uint32_t k = n; k-- > 0;) a[k] = f.pop();
    Value out;
    Status s = regexProc(in, f, a, out);
    if (s != Status::Ok) return s;
    f.push(std::move(out));
    return Status::Ok;
}

Status opImageArglist(Interp& in, Frame& f, const Ins&) {  // image(named = ..., ...) / image(arglist(...))
    Value al = f.pop();
    std::vector<Value> pos;
    std::vector<std::pair<std::string, Value>> named;
    if (al.isList()) {
        const List* l = al.list();
        for (const Value& e : *l) {
            if (e.isString() && l->assocHas(e)) {
                named.emplace_back(std::string(e.str()->view()), l->assocGet(e));
                continue;
            }
            pos.push_back(e);
        }
    } else if (!al.isNull())
        pos.push_back(al);
    int t = in.prog.typeByPath("/image");
    Value obj = in.instantiate(t);
    std::vector<Value> args;
    if (Status s = imageNewArgs(in, f, pos, named, true, args); s != Status::Ok) return s;
    Status s = builtinConstruct(in, f, t, obj, pos, named);
    if (s != Status::Ok) return s;
    return callNew(in, f, t, std::move(obj), args, Value(), false);
}
template <int N>
Status opImagePos(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = N ? static_cast<uint32_t>(N) : i.a;
    n = std::min(n, f.sp);
    std::vector<Value> a(n);
    for (uint32_t k = n; k-- > 0;) a[k] = f.pop();
    int t = in.prog.typeByPath("/image");
    Value obj = in.instantiate(t);
    std::vector<Value> args;
    imageNewArgs(in, f, a, {}, false, args);
    Status s = builtinConstruct(in, f, t, obj, a, {});
    if (s != Status::Ok) return s;
    return callNew(in, f, t, std::move(obj), args, Value(), false);
}

// F[key]: a handle on one entry. It is a pointer datum of kind 2: o = the savefile, n = the key text.
Status opSaveIndex(Interp& in, Frame& f, const Ins&) {
    Value key = f.pop(), recv = f.pop();
    if (!recv.isHeap() || recv.isString() || recv.isList() || in.typeOf(recv) != in.prog.saveType) {
        f.push(Value());
        return Status::Ok;
    }
    if (Value nth; saveIndex(in, recv, key, nth) || key.isNull()) {
        f.push(std::move(nth));
        return Status::Ok;
    }
    Value p = in.instantiate(in.prog.ptrType);
    Datum* d = p.datum();
    auto set = [&](const char* nm, Value v) { d->set(d->type()->slotOf(in.heap.strings().find(nm)), std::move(v)); };
    set("o", recv);
    set("n", in.str(in.toText(key)));
    set("k", Value::number(2));
    f.push(std::move(p));
    return Status::Ok;
}

bool slotParts(Interp& in, const Value& h, Value& sf, std::string& key) {
    if (!h.isHeap() || h.isString() || h.isList() || in.typeOf(h) != in.prog.ptrType) return false;
    Datum* d = h.datum();
    auto get = [&](const char* nm) { return d->get(d->type()->slotOf(in.heap.strings().find(nm))); };
    if (numOf(get("k")) != 2) return false;
    sf = get("o");
    Value n = get("n");
    key = n.isString() ? std::string(n.str()->view()) : std::string();
    return sf.isHeap();
}

Status opSaveRead(Interp& in, Frame& f, const Ins&) {
    Value h = f.pop(), sf;
    std::string key;
    Value out;
    Status st;
    if (slotParts(in, h, sf, key))
        st = saveRead(in, f, sf, key, out);
    else if (h.isHeap() && !h.isString() && !h.isList() && in.typeOf(h) == in.prog.saveType)
        st = saveReadNext(in, f, h, out);
    else
        st = in.raise(f, "bad input src");
    if (st == Status::Ok) f.push(std::move(out));
    return st;
}

Status opIsIcon(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    bool r = v.isHeap() && !v.isString() && !v.isList() && bkindOfType(in, in.typeOf(v)) == BK_Icon;
    if (const dmb::RscResource* rr = in.prog.resourceOf(v)) {  // an icon file is an icon
        r = resourceIsIcon(in, *rr);
    } else if (in.prog.isResource(v) && v.immediateId() >= Program::kIconCacheBase) {
        r = true;  // an icon derived from an icon file
    } else if (in.givenName(v)) {
        r = iconIsPicture(in, v);  // a file a player gave: what it holds decides, not its name
    }
    f.condFlag = r;
    f.push(boolv(r));
    return Status::Ok;
}

// The _dm_db_* procs, the MySQL family: handles are made, nothing connects, no query returns a row. (The SQLite
// objects, /database and /database/query, are database.cpp.)
Status opDbNew(Interp& in, Frame& f, const Ins& i) {
    int t = in.prog.typeByPath(i.op == 0xe9 ? "/database" : "/database/query");
    f.push(t < 0 ? Value() : in.instantiate(t));
    return Status::Ok;
}
template <uint32_t N, int Result>  // pop N, push a number (-1: the empty string)
Status opDbFixed(Interp& in, Frame& f, const Ins&) {
    for (uint32_t k = 0; k < N && f.sp; ++k) (void)f.pop();
    f.push(Result < 0 ? in.str("") : Value::number(static_cast<float>(Result)));
    return Status::Ok;
}
Status opDbQuote(Interp& in, Frame& f, const Ins&) {
    Value s = f.pop();
    (void)f.pop();
    std::string t = s.isNull() ? "" : in.toText(s), o = "'";
    for (char c : t) {
        if (c == '\'') o += '\'';
        o += c;
    }
    o += '\'';
    f.push(in.str(o));
    return Status::Ok;
}
Status opDbColumns(Interp& in, Frame& f, const Ins&) {
    (void)f.pop();
    (void)f.pop();
    f.push(makeList(in));
    return Status::Ok;
}

}  // namespace

bool savefileStore(Interp& in, Frame& f, const Value& slot, const Value& v, Status& st) {
    Value sf;
    std::string key;
    if (slotParts(in, slot, sf, key))
        st = saveWrite(in, f, sf, key, v);
    else if (slot.isHeap() && !slot.isString() && !slot.isList() && in.typeOf(slot) == in.prog.saveType)
        st = saveWriteNext(in, f, slot, v);
    else
        return false;
    return true;
}

void registerBuiltinOps() {
    reg(0x28, opIsIcon, "ISICON");
    reg(0xe9, opDbNew, "DB_NEW_CON");
    reg(0xea, opDbNew, "DB_NEW_QUERY");
    reg(0xeb, opDbFixed<6, 0>, "DB_CONNECT");
    reg(0xec, opDbFixed<5, 0>, "DB_EXECUTE");
    reg(0xed, opDbFixed<3, 0>, "DB_NEXT_ROW");
    reg(0xee, opDbFixed<1, -1>, "DB_ERROR_MSG");
    reg(0xef, opDbFixed<1, 1>, "DB_CLOSE");
    reg(0xf0, opDbFixed<1, 0>, "DB_IS_CONNECTED");
    reg(0xf1, opDbFixed<1, 0>, "DB_ROWS_AFFECTED");
    reg(0xf2, opDbFixed<1, 0>, "DB_ROW_COUNT");
    reg(0xf3, opDbQuote, "DB_QUOTE");
    reg(0xf4, opDbColumns, "DB_COLUMNS");
    reg(0xb0, opSaveIndex, "SAVEINDEX");
    reg(0xaf, opSaveRead, "SAVEREAD");
    reg(0x12a, opMakeN<&kPathMatrix>, "MATRIX");
    reg(0x17f, opPixloc, "PIXLOC");
    reg(0x180, opVector, "VECTOR");
    reg(0x13a, opRegex, "REGEX");
    reg(0xd3, opImageArglist, "IMAGE");
    reg(0x61, opImagePos<2>, "IMAGE2");
    reg(0xd4, opImagePos<0>, "IMAGEN");
}

}  // namespace within::vm
