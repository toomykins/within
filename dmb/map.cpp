// What the types look like, the map's cells and the objects on it.
#include <cstring>

#include "loader.h"

namespace within::dmb {

namespace {
constexpr int kMouseOpacityShift = 12;
// The mouse procs in the flags: a hover proc in the low half, MouseMove and MouseWheel in the high one.
constexpr uint32_t kHoverBit = 0x0800, kMouseMoveWheelBits = 0x0018;

float f32(uint32_t b) {
    float f;
    std::memcpy(&f, &b, 4);
    return f;
}
}  // namespace

bool Appearance::varNum(const std::string& n, float* out) const {
    for (const ApprVar& v : vars)
        if (v.name == n && v.tag == 0x2a) {
            *out = v.num;
            return true;
        }
    return false;
}

bool Appearance::varStr(const std::string& n, std::string* out) const {
    for (const ApprVar& v : vars)
        if (v.name == n && v.tag == 0x06) {
            *out = v.str;
            return true;
        }
    return false;
}

const Tile* Map::at(int x, int y, int z) const {
    if (x < 1 || y < 1 || z < 1 || x > maxX || y > maxY || z > maxZ) return nullptr;
    const int64_t idx = (int64_t(z - 1) * maxY + (y - 1)) * maxX + (x - 1);
    if (idx < 0 || idx >= int64_t(tiles.size())) return nullptr;
    return &tiles[size_t(idx)];
}

Appearance Loader::appearanceOf(const TypeRecord& t) const {
    auto text = [&](uint32_t ref) { return ref == kNone ? std::string() : d.codeString(ref); };
    Appearance a;
    a.path = text(t.path);
    a.name = text(t.name);
    a.kind = t.kind;
    a.hasAppearance = t.kind == 0x01 || t.kind == 0x0f;
    if (!a.hasAppearance) return a;
    a.iconResIndex = t.icon;
    a.iconStateRef = t.iconState;
    a.iconState = text(t.iconState);
    a.maptextW = t.maptextW, a.maptextH = t.maptextH;
    if (t.kind == 0x01) a.suffix = text(t.suffix);
    a.iconRef = t.kind == 0x01 ? kWorldDefaultIcon : t.suffix;
    a.dir = t.dir;
    a.flags = uint8_t(t.flags);
    a.mouseOpacityBits = uint8_t((t.flags >> kMouseOpacityShift) & 3);
    const uint32_t high = uint32_t(t.flags >> 16);
    a.appearanceFlags = uint16_t(high >> 5);
    a.mouseProcBits = (uint32_t(t.flags) & kHoverBit) | (high & kMouseMoveWheelBits) << 16;
    a.layer = t.layer;
    auto floats = [&](int at, size_t n) {
        std::vector<float> out(at ? n : 0);
        Reader r(d.raw_, at, d.wide);
        for (float& f : out) f = r.f32();
        return out;
    };
    a.transform = floats(t.transformAt, 6);
    a.colorMatrix = floats(t.colorAt, 20);
    a.vars = d.apprVars(t.look);
    a.varStr("color", &a.color);
    return a;
}

// The vars of a look that have no field in the type record: a name, a word with the tag and the high bits of the
// value, and the value in one word, or two for a number.
std::vector<ApprVar> Dmb::apprVars(uint32_t ord) const {
    std::vector<ApprVar> out;
    const List l = list(ord);
    for (int i = 0; i + 3 <= l.size;) {
        ApprVar v;
        v.name = codeString(l[i]);
        v.tag = l[i + 1] & 0xff;
        const int n = v.tag == 0x2a ? 4 : 3;
        if (i + n > l.size) break;
        const uint32_t val = l[i + 1] >> 8 << 16 | (l[i + 2] & 0xffff);
        if (v.tag == 0x2a)
            v.num = f32(l[i + 2] << 16 | (l[i + 3] & 0xffff));
        else if (v.tag == 0x06)
            v.str = codeString(val);
        else
            v.num = float(val);
        i += n;
        out.push_back(std::move(v));
    }
    return out;
}

void Loader::loadMap() {
    Map& m = d.map;
    m.maxX = d.grid.maxX, m.maxY = d.grid.maxY, m.maxZ = d.grid.maxZ;
    const size_t n = size_t(m.maxX) * size_t(m.maxY) * size_t(m.maxZ);
    m.tiles.reserve(n);
    for (Reader r(d.raw_, cells, d.wide); m.tiles.size() < n;) {
        Tile t;
        t.turfPop = r.ref(), t.areaPop = r.ref();
        const uint32_t under = r.ref();
        for (int k = r.u8(); k > 0; k--) {
            if (under != kNone) m.turfStacks.emplace_back(uint32_t(m.tiles.size()), under);
            m.tiles.push_back(t);
        }
    }
    m.placements.reserve(placementCount);
    Reader r(d.raw_, placements, d.wide);
    int cell = 0;
    for (uint32_t i = 0; i < placementCount; i++) {
        cell += r.u16();
        const uint32_t prefab = r.ref();
        // A gap of more cells than fit in 16 bits is bridged by entries without an object.
        if (prefab >= m.protos.size() || m.protos[prefab].global < 0) continue;
        m.placements.push_back(Placement{cell % m.maxX + 1, cell / m.maxX % m.maxY + 1, cell / m.maxX / m.maxY + 1,
                                         prefab, m.protos[prefab].global});
    }
}

std::vector<uint32_t> Dmb::turfsUnder(uint32_t ord) const {
    std::vector<uint32_t> out;
    const List l = list(ord);
    for (int i = 0; i < l.size; i++)
        if (l[i] < map.protos.size() && map.protos[l[i]].global >= 0) out.push_back(l[i]);
    return out;
}

}  // namespace within::dmb
