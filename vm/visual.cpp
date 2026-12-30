// What an assignment to a visual var of an atom, image or mutable_appearance stores.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "host.h"
#include "icon.h"
#include "ops.h"

namespace within::vm {

namespace {

enum Kind : uint8_t {
    kNone,
    kText,         // a text or null
    kScreenLoc,    // the same, and an empty text is null
    kFloat,        // a number
    kGlide,        // a size: never negative
    kStepSize,     // the same, and 0 is the tile size
    kBool,         // whether the value is true
    kSmall,        // -127..127
    kByte,         // 0..255
    kPlane,        // 16 bits, wrapping
    kOffset,       // -32767..32767
    kSpan,         // 1..65535 read as 16 signed bits
    kTextSpan,     // 0..65535, and 0 is 32 except on a mutable_appearance
    kVisFlags,     // 0..65535
    kFlags,        // the low 12 bits of that
    kOpacityBits,  // two bits
    kAnimMove,     // two bits
    kPointer,      // 0..7, a text, a file or an appearance
    kGender,
    kDir,
    kIcon,
    kColor,
    kAlpha,
    kTransform,
};

struct Named {
    const char* name;
    Kind kind;
};
constexpr Named kVars[] = {{"icon_state", kText},
                           {"maptext", kText},
                           {"suffix", kText},
                           {"text", kText},
                           {"render_source", kText},
                           {"render_target", kText},
                           {"desc", kText},
                           {"name", kText},
                           {"screen_loc", kScreenLoc},
                           {"layer", kFloat},
                           {"step_x", kFloat},
                           {"step_y", kFloat},
                           {"glide_size", kGlide},
                           {"step_size", kStepSize},
                           {"opacity", kBool},
                           {"density", kBool},
                           {"mouse_drop_zone", kBool},
                           {"override", kBool},
                           {"invisibility", kSmall},
                           {"luminosity", kSmall},
                           {"infra_luminosity", kSmall},
                           {"blend_mode", kByte},
                           {"plane", kPlane},
                           {"pixel_x", kOffset},
                           {"pixel_y", kOffset},
                           {"pixel_z", kOffset},
                           {"pixel_w", kOffset},
                           {"icon_w", kOffset},
                           {"icon_z", kOffset},
                           {"maptext_x", kOffset},
                           {"maptext_y", kOffset},
                           {"bound_x", kOffset},
                           {"bound_y", kOffset},
                           {"bound_width", kSpan},
                           {"bound_height", kSpan},
                           {"maptext_width", kTextSpan},
                           {"maptext_height", kTextSpan},
                           {"vis_flags", kVisFlags},
                           {"appearance_flags", kFlags},
                           {"mouse_opacity", kOpacityBits},
                           {"animate_movement", kAnimMove},
                           {"mouse_over_pointer", kPointer},
                           {"mouse_drag_pointer", kPointer},
                           {"mouse_drop_pointer", kPointer},
                           {"gender", kGender},
                           {"dir", kDir},
                           {"icon", kIcon},
                           {"color", kColor},
                           {"alpha", kAlpha},
                           {"transform", kTransform}};

// The number a value stands for, without its fraction and held to a range; anything else is 0.
double whole(const Value& v, double lo, double hi) {
    double x = v.isNumber() ? double(v.num()) : 0.0;
    if (std::isnan(x)) x = 0;
    return std::max(lo, std::min(hi, std::trunc(x)));
}
Value numv(double d) { return Value::number(static_cast<float>(d)); }

Value hexColor(Heap& heap, int r, int g, int b) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", r & 255, g & 255, b & 255);
    return heap.str(buf);
}

int byteOf(float x) { return int(std::lround(std::max(0.0f, std::min(1.0f, x)) * 255.0f)); }

bool textColor(const Value& v, icon::Px& c, bool& hasAlpha) {
    if (v.isString() && (v.str()->view() == "none" || v.str()->view() == "transparent")) {
        c = {0, 0, 0, 0};
        return hasAlpha = true;
    }
    return v.isString() && icon::parseColor(std::string(v.str()->view()), c, hasAlpha);
}

}  // namespace

ColorKind colorOfList(const List& l, float alpha, float (&m)[20], int& newAlpha) {
    std::fill(std::begin(m), std::end(m), 0.0f);
    newAlpha = -1;
    const uint32_t n = l.size();
    bool alphaRow = false;  // the last row came as a colour, whose alpha the var takes too
    if (n >= 3 && n <= 5) {
        for (uint32_t k = 0; k < n; ++k) {
            const Value& e = l.at(k);
            float* row = m + k * 4;
            icon::Px c;
            bool hasAlpha = false;
            if (e.isNumber()) {
                if (k < 4) row[k] = e.num() / 255.0f;
                alphaRow = alphaRow || k == 3;
            } else if (textColor(e, c, hasAlpha)) {
                row[0] = float(c.r) / 255, row[1] = float(c.g) / 255, row[2] = float(c.b) / 255;
                if (hasAlpha) row[3] = float(c.a) / 255;
                if (k == 3 && !hasAlpha) row[3] = alpha / 255;
                alphaRow = alphaRow || (k == 3 && hasAlpha);
            } else if (k < 4) {
                row[k] = 1;
                alphaRow = alphaRow || k == 3;
            }
        }
        if (n == 3) m[15] = alpha / 255;
    } else if (n >= 9 && n <= 12) {
        for (uint32_t k = 0; k < n; ++k) m[k < 9 ? k / 3 * 4 + k % 3 : 16 + k - 9] = numOf(l.at(k));
        m[15] = alpha / 255;
    } else if (n >= 16) {
        for (uint32_t k = 0; k < 20 && k < n; ++k) m[k] = numOf(l.at(k));
    } else {
        return ColorKind::None;
    }
    if (alphaRow) newAlpha = byteOf(m[15]);
    // A matrix that only scales is the colour it scales by.
    for (int k = 0; k < 20; ++k) {
        bool diagonal = k == 0 || k == 5 || k == 10 || k == 15;
        if (diagonal ? !(m[k] >= 0 && m[k] <= 1) : m[k] != 0) return ColorKind::Matrix;
    }
    newAlpha = byteOf(m[15]);
    return byteOf(m[0]) == 255 && byteOf(m[5]) == 255 && byteOf(m[10]) == 255 ? ColorKind::None : ColorKind::Scalar;
}

int visualVarKind(std::string_view name) {
    for (const Named& n : kVars)
        if (name == n.name) return n.kind;
    return kNone;
}

bool coerceVisual(Interp* in, Heap& heap, int kind, uint8_t family, Value& v) {
    switch (kind) {
        case kText:
            if (!v.isString()) v = Value();
            break;
        case kScreenLoc:
            if (!v.isString() || (v.str()->len() == 0 && family != kVisMutable)) v = Value();
            break;
        case kFloat:
            if (!v.isNumber()) v = numv(0);
            break;
        case kGlide: v = numv(v.isNumber() ? std::fabs(v.num()) : 0); break;
        case kStepSize:
            v = numv(v.isNumber() && v.num() != 0 ? std::fabs(v.num()) : in ? float(in->prog.dmb.iconSize()) : 32);
            break;
        case kBool: v = numv(truthy(v) ? 1 : 0); break;
        case kSmall: v = numv(whole(v, -127, 127)); break;
        case kByte:
        case kAlpha: v = numv(whole(v, 0, 255)); break;
        case kPlane:
            v = numv(static_cast<int16_t>(static_cast<uint16_t>(int64_t(whole(v, -2147483647, 2147483647)) & 0xffff)));
            break;
        case kOffset: v = numv(whole(v, -32767, 32767)); break;
        case kSpan: v = numv(static_cast<int16_t>(static_cast<uint16_t>(whole(v, 1, 65535)))); break;
        case kTextSpan: {
            double w = whole(v, 0, 65535);
            v = numv(w == 0 && family != kVisMutable ? 32 : w);
            break;
        }
        case kVisFlags: v = numv(whole(v, 0, 65535)); break;
        case kFlags: v = numv(int(whole(v, 0, 65535)) & 0xfff); break;
        case kOpacityBits: v = numv(int(whole(v, -127, 127)) & 3); break;
        case kAnimMove: v = numv(double(uint64_t(whole(v, 0, 4294967295.0)) & 3)); break;
        case kPointer:
            if (v.isNumber()) {
                if (whole(v, 0, 7) != double(v.num())) v = Value();
            } else if (!v.isNull() && !v.isString() && in && !in->prog.isResource(v) && !in->isFileValue(v)) {
                v = iconIsIcon(*in, v) ? in->lookOfPart(v) : isAppearanceSource(*in, v) ? in->lookOf(v) : Value();
            }
            break;
        case kDir: {
            double t = whole(v, -65535, 65535);
            if (family == kVisMovable) {
                if (t <= 0) return false;
                v = numv(std::min(t, 255.0));
            } else if (family == kVisImage) {
                v = numv(std::max(0.0, std::min(t, 255.0)));
            } else if (family == kVisMutable) {
                v = numv(int(std::max(-127.0, std::min(t, 127.0))) & 255);
            } else {
                v = numv(t < 0 ? 0 : double(int64_t(t) & 255));
            }
            break;
        }
        case kIcon:
            if (v.isNull() || !in) break;
            if (iconIsIcon(*in, v))
                v = iconAsResource(*in, v);  // later edits to the /icon do not reach the atom
            else if (in->isFileValue(v))
                v = fileAsIcon(*in, v);
            else if (!in->prog.isResource(v))
                v = Value();
            break;
        case kColor:
            if (v.isString()) {
                icon::Px c;
                bool hasAlpha = false;
                v = textColor(v, c, hasAlpha) ? hexColor(heap, c.r, c.g, c.b) : Value();
            } else if (!v.isList()) {
                v = Value();
            }
            break;
        case kTransform:
            if (in && !v.isNull()) v = transformStored(*in, v);
            break;
        default: break;
    }
    return true;
}

int textAlpha(const Value& color) {
    icon::Px c;
    bool hasAlpha = false;
    return textColor(color, c, hasAlpha) && hasAlpha ? c.a : -1;
}

int Interp::visualKindOf(const DmString* name) {
    if (visualKinds_.empty()) {
        visualKinds_.resize(256);
        for (const Named& n : kVars) {
            const DmString* s = heap.strings().find(n.name);
            if (!s) continue;
            size_t h = visualHash(s);
            while (visualKinds_[h].first) h = (h + 1) & 255;
            visualKinds_[h] = {s, uint8_t(n.kind)};
        }
    }
    for (size_t h = visualHash(name); visualKinds_[h].first; h = (h + 1) & 255)
        if (visualKinds_[h].first == name) return visualKinds_[h].second;
    return kNone;
}

void Interp::face(Datum* d, int dir) {
    const uint16_t s = d->type()->slotOf(prog.nm.dir);
    if (s == ObjType::kNoSlot) return;
    const Value v = Value::number(float(dir));
    if (d->peek(s).identical(v)) return;
    d->set(s, v);
    d->noteDir(Datum::kDirSet);
}

bool Interp::storeVisual(Datum* d, const DmString* name, Value& v, const char** error) {
    const uint8_t family = prog.types[d->vmFlags]->visFamily;
    if (!family) return true;
    const int kind = visualKindOf(name);
    if (kind == kNone) return true;
    if (kind == kGender) {
        std::string_view s = v.isString() ? v.str()->view() : std::string_view();
        if (s == "neuter" || s == "male" || s == "female" || s == "plural") return true;
        if (error) *error = "bad gender";
        return false;
    }
    if (kind != kColor && kind != kAlpha) {
        const bool stores = coerceVisual(this, heap, kind, family, v);
        if (stores && family != kVisFixed) {
            if (kind == kDir ? family != kVisMovable || !d->peek(d->type()->slotOf(name)).identical(v)
                             : kind == kScreenLoc && v.isString())
                d->noteDir(Datum::kDirSet);
        }
        return stores;
    }
    const uint16_t cs = d->type()->slotOf(prog.nm.color), as = d->type()->slotOf(prog.nm.alpha);
    if (cs == ObjType::kNoSlot || as == ObjType::kNoSlot) return true;
    const Value cur = d->peek(cs);
    // While a thing wears a matrix, its alpha lives in the matrix and the var keeps what it was.
    const bool matrix = cur.isList() && cur.list()->role() == List::kColorMatrix;
    if (kind == kAlpha) {
        coerceVisual(this, heap, kind, family, v);
        if (!matrix) {
            if (cur.isList()) d->set(cs, Value());  // a mutable_appearance loses the list it was given
            return true;
        }
        Value l = heap.newList(20);
        l.list()->setRole(List::kColorMatrix);
        for (uint32_t k = 0; k < 20; ++k)
            l.list()->append(k >= 12 && k < 15 ? Value::number(0)
                             : k == 15         ? Value::number(v.num() / 255.0f)
                                               : cur.list()->at(k));
        d->set(cs, std::move(l));
        return false;
    }
    if (family == kVisMutable && !v.isNull() && !v.isString() && !v.isList()) return false;
    if (v.isList()) {
        if (family != kVisMutable) settleColor(d, v);
        return true;
    }
    if (v.isString()) {
        int a = textAlpha(v);
        if (a < 0 && matrix) a = byteOf(numOf(cur.list()->at(15)));
        if (a >= 0) d->set(as, Value::number(float(a)));
    }
    coerceVisual(this, heap, kind, family, v);
    return true;
}

void Interp::settleColor(Datum* d, Value& v) {
    const uint16_t as = d->type()->slotOf(prog.nm.alpha);
    float m[20];
    int a = -1;
    ColorKind k = colorOfList(*v.list(), as == ObjType::kNoSlot ? 255.0f : numOf(d->peek(as)), m, a);
    if (const Value cur = d->peek(d->type()->slotOf(prog.nm.color));
        k != ColorKind::Matrix && cur.isList() && cur.list()->role() == List::kColorMatrix &&
        cur.list()->size() == 20 &&
        std::equal(m, m + 20, cur.list()->begin(), [](float x, const Value& e) { return numOf(e) == x; })) {
        v = cur;  // the matrix it wears already, even one that is no more than a colour
        return;
    }
    if (a >= 0 && as != ObjType::kNoSlot) d->set(as, Value::number(float(a)));
    if (k == ColorKind::None) {
        v = Value();
    } else if (k == ColorKind::Scalar) {
        v = hexColor(heap, byteOf(m[0]), byteOf(m[5]), byteOf(m[10]));
    } else {
        v = heap.newList(20);
        for (float x : m) v.list()->append(Value::number(x));
        v.list()->setRole(List::kColorMatrix);
    }
}

}  // namespace within::vm
