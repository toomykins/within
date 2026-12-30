// The mob table and the world record.
#include "loader.h"

namespace within::dmb {

void Loader::readMobs(Reader& r) {
    const uint32_t n = r.count(2 * r.refSize() + 1);
    d.mobVars.reserve(n);
    d.mobEnum_.reserve(n);
    for (uint32_t i = 0; i < n && r.ok(); i++) {
        MobVars m;
        m.typeOrdinal = int(r.ref());
        r.ref();
        m.sight = r.u8();
        if (m.sight & 0x80) {
            m.isLong = true;
            m.sight = uint16_t(r.u32() & ~0x80u);
            m.seeInDark = r.u8();
            m.seeInvisible = r.u8();
        }
        d.mobVars.push_back(m);
        d.mobEnum_.push_back(m.typeOrdinal);
    }
}

void Loader::readWorld(Reader& r) {
    const int ver = d.header.version, minVer = d.header.minVersion;
    auto since = [&](int v) { return d.wide || ver >= v; };
    auto text = [&](uint32_t ref) { return ref == kNone ? std::string() : d.codeString(ref); };
    WorldRecord& w = d.world;
    w.mobOrd = r.ref(), w.turfOrd = r.ref(), w.areaOrd = r.ref();
    r.ref();  // the list of its procs
    w.globalInit = r.ref();
    r.ref();
    w.name = text(r.ref());
    if (!since(0x170)) r.u16();
    w.tickLag = int(std::min<uint32_t>(r.u32(), INT32_MAX));
    if (w.tickLag > 0) w.fps = int((1000 + int64_t(w.tickLag) / 2) / w.tickLag);
    r.ref();
    if (since(0x134)) r.ref();
    if (minVer >= 0x203) r.u16(), r.u16();
    r.u8(), r.u8();
    if (since(0x19f)) r.u16();
    r.u8();
    if (since(0xe6)) {
        r.ref();
        const uint32_t scripts = ver > 0x1fa ? r.fits(r.u16(), r.refSize()) : 1;
        r.skip(int64_t(scripts) * r.refSize());
    }
    if (since(0xe8)) {
        const int16_t view = int16_t(r.u16());  // a radius, or two sizes when the high byte is set
        w.viewW = view > 0xff ? view >> 8 : int16_t(2 * view + 1);
        w.viewH = view > 0xff ? view & 0xff : w.viewW;
        if (w.viewW >= 1) w.worldView = (w.viewW - 1) / 2;
    }
    if (!d.wide && ver >= 0xeb && ver < 0x170) r.u16();
    if (!d.wide && ver >= 0xec && ver < 0x170) r.u16();
    if (since(0x155)) r.ref();  // the hub password
    if (since(0x10a)) {
        w.status = text(r.ref());
        r.u32();
        w.version = int32_t(r.u32());
    }
    if (since(0x110)) {
        r.u16();  // cache_lifespan
        w.commandText = text(r.ref());
        r.ref();
    }
    if (since(0x114)) w.hub = text(r.ref());
    if (since(0x131)) r.ref();
    if (since(0x168)) w.skin = r.ref();
    if (minVer >= 0x1c7) {
        w.iconW = r.u16(), w.iconH = r.u16();
        r.u16();
    }
}

// The path of a type that descends from root, or nothing.
std::string Loader::typeUnder(uint32_t ord, const char* root) const {
    uint32_t t = ord;
    for (size_t steps = 0; t < d.types.size() && steps < d.types.size(); steps++) {
        if (d.typePath(d.types[t]) == root) return d.typePath(d.types[ord]);
        t = d.types[t].parentRef;
    }
    return {};
}

void Loader::loadWorldTypes() {
    WorldRecord& w = d.world;
    if (w.mobOrd < d.mobEnum_.size()) w.mobPath = typeUnder(uint32_t(d.mobEnum_[w.mobOrd]), "/mob");
    w.turfPath = typeUnder(w.turfOrd, "/turf");
    w.areaPath = typeUnder(w.areaOrd, "/area");
}

}  // namespace within::dmb
