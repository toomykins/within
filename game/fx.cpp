// The appearance-effect vars of a live atom: `transform`, the matrix form of `color`, `filters`,
// `render_source` and `render_target`. What the wire cannot yet
// carry is refused and counted, never guessed.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "../vm/ops.h"
#include "game.h"

namespace within::game {

namespace {

constexpr uint32_t kFSize = 0x01, kFColor = 0x02, kFX = 0x04, kFY = 0x08, kFOffset = 0x10, kFFlags = 0x20,
                   kFIcon = 0x100, kFRenderSource = 0x200, kFMatrix = 0x400;

// The wire form of a filter type: its number, and the bits its parameters take besides the shared ones.
struct FType {
    const char* name;
    uint8_t code;
};
constexpr FType kFilterTypes[] = {{"blur", 1},   {"outline", 2},      {"drop_shadow", 3},   {"motion_blur", 4},
                                  {"wave", 5},   {"ripple", 6},       {"alpha", 7},         {"displace", 8},
                                  {"color", 9},  {"radial_blur", 10}, {"angular_blur", 11}, {"rays", 12},
                                  {"layer", 13}, {"bloom", 14}};

uint32_t bitsOf(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

const float kIdentityMatrix[20] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0};

uint32_t filterBit(uint8_t type, std::string_view name) {
    const bool rays = type == 12;
    if (name == "size") return kFSize;
    if (name == "x") return kFX;
    if (name == "y") return kFY;
    if (name == "offset" || name == "radius") return kFOffset;
    if (name == "flags" || name == "space") return kFFlags;
    if (name == "repeat" || name == "density") return 0x40;
    if (name == "icon") return kFIcon;
    if (name == "render_source") return kFRenderSource;
    if (name == "falloff" || (rays && name == "threshold")) return 0x800;
    if (name == "threshold") return kFColor;
    if (name == "factor") return 0x1000;
    if (name == "blend_mode") return 0x2000;
    if (name == "transform") return 0x4000;
    if (name == "color") return type == 2 || type == 3 ? kFColor : kFMatrix;
    return 0;
}

std::map<std::string, int>& refusalMap() {
    static std::map<std::string, int> m;
    return m;
}
void refuse(const std::string& why) { refusalMap()[why]++; }

bool hexNib(char c, int& v) {
    if (c >= '0' && c <= '9')
        v = c - '0';
    else if (c >= 'a' && c <= 'f')
        v = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F')
        v = c - 'A' + 10;
    else
        return false;
    return true;
}

// A DM colour string as r, g, b, a bytes; hasAlpha says whether the string carried its own.
bool parseDmColor(const Value& v, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a, bool& hasAlpha) {
    if (!v.isString()) return false;
    std::string s(v.str()->view());
    if (!s.empty() && s[0] == '#') s.erase(0, 1);
    if (s.size() != 3 && s.size() != 4 && s.size() != 6 && s.size() != 8) return false;
    int n[8] = {};
    for (size_t i = 0; i < s.size(); i++)
        if (!hexNib(s[i], n[i])) return false;
    hasAlpha = s.size() == 4 || s.size() == 8;
    a = 0xff;
    if (s.size() <= 4) {
        r = uint8_t(n[0] * 17), g = uint8_t(n[1] * 17), b = uint8_t(n[2] * 17);
        if (s.size() == 4) a = uint8_t(n[3] * 17);
    } else {
        r = uint8_t(n[0] << 4 | n[1]), g = uint8_t(n[2] << 4 | n[3]), b = uint8_t(n[4] << 4 | n[5]);
        if (s.size() == 8) a = uint8_t(n[6] << 4 | n[7]);
    }
    return true;
}

std::vector<Value> elementsOf(const Value& v) {
    std::vector<Value> out;
    if (!v.isList()) return out;
    for (const Value& e : *v.list()) out.push_back(e);
    return out;
}

}  // namespace

std::map<std::string, int> fxRefusals() { return refusalMap(); }
void resetFxRefusals() { refusalMap().clear(); }

// DM's expansion of the short colour-matrix forms to the wire's 20 slots.
bool colorMatrix20(const std::vector<Value>& args, float (&m)[20]) {
    std::fill(std::begin(m), std::end(m), 0.0f);
    if (args.empty()) return false;
    if (args[0].isString() || args[0].isNull()) {
        if (args.size() < 3 || args.size() > 4) return false;
        for (size_t i = 0; i < args.size(); i++) {
            uint8_t r, g, b, a;
            bool hasAlpha;
            if (!parseDmColor(args[i], r, g, b, a, hasAlpha)) return false;
            m[i * 4 + 0] = float(r) / 255, m[i * 4 + 1] = float(g) / 255, m[i * 4 + 2] = float(b) / 255;
            m[i * 4 + 3] = hasAlpha ? float(a) / 255 : (i == 3 ? 1.0f : 0.0f);
        }
        if (args.size() == 3) m[12] = m[13] = m[14] = 0, m[15] = 1;
        return true;
    }
    auto num = [&](size_t i) { return args[i].isNumber() ? args[i].num() : 0.0f; };
    if (args.size() == 9 || args.size() == 12) {
        for (size_t i = 0; i < args.size() / 3; i++) {
            size_t base = i < 3 ? i * 4 : 16;
            for (size_t j = 0; j < 3; j++) m[base + j] = num(i * 3 + j);
        }
        m[15] = 1;
        return true;
    }
    if (args.size() == 16 || args.size() == 20) {
        for (size_t i = 0; i < args.size(); i++) m[i] = num(i);
        return true;
    }
    return false;
}

bool Game::isType(const Value& v, const char* path) const {
    if (!v.isHeap() || v.isString() || v.isList()) return false;
    int t = interp_->typeOf(v);
    return t >= 0 && interp_->prog.types[size_t(t)]->path == path;
}

// An interned string used only to look a key up: absent from the table means no list holds it.
Value Game::keyOf(const char* s) const {
    DmString* d = const_cast<Heap&>(heap_).strings().find(s);
    return d ? Value::of(d) : Value();
}

// `atom.transform` as the six cells of matrix(a, b, c, d, e, f); the identity is no transform at all.
bool Game::transformOf(const Value& v, float (&m)[6]) {
    std::vector<Value> comps;
    if (isType(v, "/matrix")) {
        static constexpr Name kCells[] = {"a", "b", "c", "d", "e", "f"};
        for (Name n : kCells) comps.push_back(varOf(v, n));
    } else if (v.isList()) {
        comps = elementsOf(v);
    } else {
        return false;
    }
    if (comps.size() != 6) {
        if (!comps.empty()) refuse("transform with " + std::to_string(comps.size()) + " components");
        return false;
    }
    for (size_t i = 0; i < 6; i++) {
        if (!comps[i].isNumber()) {
            refuse("transform cell is not a number");
            return false;
        }
        m[i] = comps[i].num();
    }
    static const float id[6] = {1, 0, 0, 0, 1, 0};
    return std::memcmp(m, id, sizeof id) != 0;
}

// The matrix form of `atom.color`: a list of numbers or colours. The identity is not sent.
bool Game::colorMatrixOf(const Value& v, float (&m)[20]) {
    if (!v.isList()) return false;
    std::vector<Value> comps = elementsOf(v);
    if (comps.empty()) return false;
    if (!colorMatrix20(comps, m)) {
        refuse("colour matrix with " + std::to_string(comps.size()) + " components");
        return false;
    }
    return std::memcmp(m, kIdentityMatrix, sizeof m) != 0;
}

// One filter's parameters as a wire record: all its type has, in the order of their bits.
bool Game::wireFilter(const Value& arglist, ApprFilter& out) {
    const List* l = arglist.list();
    out = {};
    out.flags = 0x01;
    std::map<uint32_t, Value> params;
    for (const Value& k : *l) {
        if (!k.isString()) return false;
        const std::string_view key = k.str()->view();
        const Value v = l->assocGet(k);
        if (key == "type") {
            for (const FType& t : kFilterTypes)
                if (v.isString() && v.str()->view() == t.name) out.type = t.code;
            if (!out.type) return false;
        } else if (key == "name") {
            out.id = v.str()->id();
        } else if (const uint32_t bit = filterBit(out.type, key)) {
            params[bit] = v;
        }
    }
    for (const auto& [bit, v] : params) {
        Bytes& b = out.params;
        out.mask |= bit;
        switch (bit) {
            case kFColor: {
                uint8_t r = 0, g = 0, blue = 0, a = 0;
                bool ha;
                parseDmColor(v, r, g, blue, a, ha);
                b.insert(b.end(), {r, g, blue, a});
                break;
            }
            case kFMatrix:
                for (const Value& m : *v.list()) put32(b, bitsOf(m.num()));
                break;
            case kFFlags: put16(b, uint16_t(v.num())); break;
            case kFIcon: put32(b, iconValueOrd(v, 0xffff)); break;
            case 0x2000: b.push_back(uint8_t(v.num())); break;
            case kFRenderSource:
                b.insert(b.end(), v.str()->view().begin(), v.str()->view().end());
                b.push_back(0);
                break;
            case 0x4000: {
                static constexpr float kNone[6] = {1, 0, 0, 0, 1, 0};
                float m[6];
                for (uint32_t k = 0; k < 6; ++k) m[k] = v.list()->at(k).num();
                const bool placed = std::memcmp(m, kNone, sizeof m) != 0;
                b.push_back(placed);
                for (int k = 0; placed && k < 6; ++k) put32(b, bitsOf(m[k]));
                break;
            }
            default: put32(b, bitsOf(v.num()));
        }
    }
    return out.type != 0;
}

std::vector<ApprFilter> Game::filtersOf(const Value& v) {
    std::vector<ApprFilter> out;
    if (!v.isList()) return out;
    for (const Value& e : *v.list()) {
        if (!interp_->isFilter(e)) continue;
        noteRead(e);
        const Value& el = e.datum()->peek(0);
        if (!el.isList()) continue;
        noteRead(el);
        ApprFilter f;
        if (!wireFilter(el, f)) continue;
        for (const ApprFilter& o : out) f.flags = uint8_t(f.flags + (o.type == f.type));  // which of its type this is
        out.push_back(std::move(f));
    }
    return out;
}

void Game::applyRuntimeFx(const Value& obj, ApprAttrs& at) {
    if (!obj.isHeap()) return;
    float m6[6];
    if (transformOf(varOf(obj, "transform"), m6)) {
        at.hasTransform = true;
        std::memcpy(at.transform, m6, sizeof m6);
    }
    if (Value c = varOf(obj, "color"); c.isList()) {
        const Value av = varOf(obj, "alpha");
        const float alpha = av.isNumber() ? av.num() : 255.0f;
        float m20[20];
        int a = -1;
        const vm::ColorKind kind = vm::colorOfList(*c.list(), alpha, m20, a);
        at.color.clear();
        at.hasColorMatrix = kind == vm::ColorKind::Matrix;
        if (at.hasColorMatrix) {  // it carries the alpha
            std::memcpy(at.colorMatrix, m20, sizeof m20);
        } else {
            if (kind == vm::ColorKind::Scalar) {
                char hex[8];
                std::snprintf(hex, sizeof hex, "#%02x%02x%02x", unsigned(std::lround(m20[0] * 255)),
                              unsigned(std::lround(m20[5] * 255)), unsigned(std::lround(m20[10] * 255)));
                at.color = hex;
            }
            if (a >= 0) at.alpha = uint8_t(a), at.alphaSet = true;
        }
    }
    Value rs = varOf(obj, "render_source"), rt = varOf(obj, "render_target");
    if (rs.isString()) at.renderSource = std::string(rs.str()->view());
    if (rt.isString()) at.renderTarget = std::string(rt.str()->view());
    at.renderSet = rs.isString() || rt.isString();
    auto fs = filtersOf(varOf(obj, "filters"));
    if (!fs.empty()) at.filters = std::move(fs);
}

}  // namespace within::game
