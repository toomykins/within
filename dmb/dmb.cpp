// The container: header lines, sections, strings and types.
#include <algorithm>
#include <cstdio>
#include <filesystem>

#include "internal.h"
#include "loader.h"

namespace within::dmb {

namespace {
constexpr uint32_t kWideFlag = 0x40000000, kMovementDescriptorFlag = 0x80000000;
constexpr uint32_t kLoopChecksOffFlag = 0x02, kSleepOfflineFlag = 0x20, kWorldViewUnsetFlag = 0x200;
constexpr int kOldestVersion = 0xde, kNewestMinVersion = 516;
constexpr int64_t kMaxCells = int64_t(1) << 24;
constexpr uint8_t kLongTypeKind = 0x0f;

// Reads "<prefix>N" or "<prefix>N M"; the count of numbers found.
int versionLine(const std::string& line, const char* prefix, int* a, int* b) {
    const std::string p(prefix);
    if (line.compare(0, p.size(), p) != 0) return 0;
    return std::max(0, std::sscanf(line.c_str() + p.size(), "%9d %9d", a, b));
}

// The version that decides the fields of a type record.
int typeVersion(const Header& h) { return h.version >= 494 && h.version <= 514 ? h.minBuild : h.minVersion; }
}  // namespace

bool legalTypeDir(uint8_t b) {
    switch (b) {
        case 0x01:
        case 0x02:
        case 0x04:
        case 0x05:
        case 0x06:
        case 0x08:
        case 0x09:
        case 0x0a: return true;
    }
    return false;
}

// ---------------------------------------------------------------- Dmb public

Dmb::~Dmb() = default;

void Dmb::dropResident() const {
    if (file_) file_->dropResident(raw_.data(), raw_.size());
}

std::unique_ptr<Dmb> Dmb::load(const std::string& path, std::string* err) {
    std::string e;
    auto f = MappedFile::open(path, err ? err : &e);
    if (!f) return nullptr;
    std::unique_ptr<Dmb> d(new Dmb());
    d->raw_ = f->bytes();
    d->file_ = std::move(f);
    {
        std::error_code ec;
        auto abs = std::filesystem::absolute(path, ec);
        d->sourcePath = ec ? path : abs.string();
    }
    if (!Loader(*d).run(err ? err : &e)) return nullptr;
    return d;
}

std::unique_ptr<Dmb> Dmb::parse(std::span<const uint8_t> data, std::string* err) {
    std::string e;
    std::unique_ptr<Dmb> d(new Dmb());
    d->raw_ = data;
    if (!Loader(*d).run(err ? err : &e)) return nullptr;
    return d;
}

std::unique_ptr<Dmb> Dmb::parseOwned(std::vector<uint8_t> data, std::string* err) {
    std::string e;
    std::unique_ptr<Dmb> d(new Dmb());
    d->owned_ = std::move(data);
    d->raw_ = {d->owned_.data(), d->owned_.size()};
    if (!Loader(*d).run(err ? err : &e)) return nullptr;
    return d;
}

std::string Dmb::codeStrings(size_t i) const {
    const StrRec& r = codeRecords[i];
    return decryptRecord(raw_, static_cast<int>(r.cs), static_cast<int>(r.n), base_);
}

std::string Dmb::codeString(int64_t ref, bool* ok) const {
    const bool found = ref >= 0 && static_cast<size_t>(ref) < codeRecords.size();
    if (ok) *ok = found;
    return found ? codeStrings(static_cast<size_t>(ref)) : std::string();
}

std::string Dmb::typePath(const Type& t) const {
    if (!typePaths_.empty() && &t >= types.data() && &t < types.data() + types.size())
        return typePaths_[size_t(&t - types.data())];
    return t.pathRef == kNone ? std::string() : codeString(t.pathRef);
}

void Dmb::cacheTypePaths() {
    std::vector<std::string> paths;
    paths.reserve(types.size());
    bool seen = false, rooted = true;
    for (const Type& t : types) {
        paths.push_back(typePath(t));
        if (paths.back().empty()) continue;
        seen = true;
        rooted = rooted && paths.back()[0] == '/';
    }
    typeTableTrusted_ = seen && rooted;
    typePaths_ = std::move(paths);
}

std::string Dmb::typeName(const Type& t) const { return typeNameSet(t) ? codeString(t.nameRef) : std::string(); }

bool Dmb::typeNameSet(const Type& t) const { return t.nameRef != kNone; }

std::string Dmb::typeDesc(const Type& t) const { return typeDescSet(t) ? codeString(t.descRef) : std::string(); }

bool Dmb::typeDescSet(const Type& t) const { return t.descRef != kNone; }

std::string Dmb::typeIconState(const Type& t) const {
    return t.iconStateRef == kNone ? std::string() : codeString(t.iconStateRef);
}

bool Dmb::typeText(const Type& t, std::string* out) const {
    if (t.textRef == kNone) return false;
    bool ok = false;
    std::string s = codeString(t.textRef, &ok);
    if (ok) *out = std::move(s);
    return ok;
}

// ---------------------------------------------------------------- container

bool Loader::run(std::string* err) {
    if (!readHeader(err)) return false;
    if (const char* what = readSections()) {
        *err = std::string("dmb: corrupt world file: ") + what;
        return false;
    }
    loadTypes();
    d.cacheTypePaths();
    loadVars();
    loadProcs();
    loadPrefabs();
    loadMap();
    loadWorldTypes();
    return true;
}

bool Loader::readHeader(std::string* err) {
    const auto& raw = d.raw_;
    if (raw.size() > size_t(INT32_MAX)) {
        *err = "dmb: file too large";
        return false;
    }
    size_t at = 0;
    auto line = [&](std::string* out) {
        const auto nl = std::find(raw.begin() + long(at), raw.end(), uint8_t('\n'));
        if (nl == raw.end()) return false;
        out->assign(raw.begin() + long(at), nl);
        at = size_t(nl - raw.begin()) + 1;
        return true;
    };
    if (raw.size() >= 2 && raw[0] == '#' && raw[1] == '!') line(&d.header.shebang);
    d.base_ = int(at);
    std::string l;
    int build = 0;
    if (!line(&l) || versionLine(l, "world bin v", &d.header.version, &build) < 1) {
        *err = "dmb: bad first header line";
        return false;
    }
    const int n = line(&l) ? versionLine(l, "min compatibility v", &d.header.minVersion, &d.header.minBuild) : 0;
    if (n < 1) {
        *err = "dmb: bad second header line";
        return false;
    }
    if (n < 2) d.header.minBuild = d.header.minVersion;
    if (d.header.version < kOldestVersion || d.header.minVersion > kNewestMinVersion) {
        *err = "dmb: unsupported version " + std::to_string(d.header.version) + ", for " +
               std::to_string(d.header.minVersion) + " and later";
        return false;
    }
    d.header.blobStart = int(at);
    return true;
}

const char* Loader::readSections() {
    const int ver = d.header.version;
    {
        Reader f(d.raw_, d.header.blobStart, false);
        d.formatFlags = f.u32();
    }
    d.wide = (d.formatFlags & kWideFlag) != 0;
    d.loopChecksOff = (d.formatFlags & kLoopChecksOffFlag) != 0;
    d.sleepOffline = (d.formatFlags & kSleepOfflineFlag) != 0;
    d.worldViewUnset = (d.formatFlags & kWorldViewUnsetFlag) != 0;
    Reader r(d.raw_, d.header.blobStart + 4, d.wide);
    const int w = r.refSize();
    if (d.formatFlags & kMovementDescriptorFlag) d.movementDescriptor = r.u32();
    d.grid.maxX = r.u16(), d.grid.maxY = r.u16(), d.grid.maxZ = r.u16();
    if (const char* what = readCells(r)) return what;
    r.u32();

    typeCount = r.count(13 * w);
    types = r.pos();
    for (uint32_t i = 0; i < typeCount && r.ok(); i++) readType(r);
    if (!r.ok()) return "types";
    readMobs(r);
    if (!r.ok()) return "mob types";
    readStrings(r);
    if (!r.ok()) return "strings";

    const uint32_t lists = r.count(2);
    d.listOffsets.reserve(lists);
    for (uint32_t i = 0; i < lists && r.ok(); i++) {
        d.listOffsets.push_back(r.pos());
        r.skip(int64_t(r.u16()) * w);
    }
    if (!r.ok()) return "lists";
    const uint32_t procs = r.count(6 * w + 3);
    d.procAt_.reserve(procs);
    for (uint32_t i = 0; i < procs && r.ok(); i++) {
        d.procAt_.push_back(r.pos());
        readProc(r, ver);
    }
    if (!r.ok()) return "procs";
    varCount = r.count(d.varStride());
    vars = r.pos();
    r.skip(int64_t(varCount) * d.varStride());
    if (ver > 0x1ff && d.header.minVersion > 0x1ff) d.globalVars_ = r.u32();
    d.argExprs_.resize(r.count(w));
    for (uint32_t& p : d.argExprs_) p = r.ref();
    if (!r.ok()) return "vars";
    prefabCount = r.count(5 + w);
    prefabs = r.pos();
    r.skip(int64_t(prefabCount) * (5 + w));
    placementCount = r.fits(r.u32(), 2 + w);
    placements = r.pos();
    int64_t cell = 0;
    const int64_t cellCount = int64_t(d.grid.maxX) * d.grid.maxY * d.grid.maxZ;
    for (uint32_t i = 0; i < placementCount; i++) {
        cell += r.u16();
        const uint32_t prefab = r.ref();
        if (cell >= cellCount || (prefab != kNone && prefab >= prefabCount)) return "map objects";
    }
    if (!r.ok()) return "map objects";
    readWorld(r);
    if (!r.ok()) return "world";
    d.resourceRefs.resize(r.count(5));
    for (ResourceRef& f : d.resourceRefs) f.resId = r.u32(), f.kind = r.u8();
    return r.ok() ? nullptr : "resources";
}

const char* Loader::readCells(Reader& r) {
    const int64_t n = int64_t(d.grid.maxX) * d.grid.maxY * d.grid.maxZ;
    cells = r.pos();
    for (int64_t cell = 0; cell < n;) {
        r.skip(3 * r.refSize());
        cell += r.u8();
        if (!r.ok() || cell > n) return "map";
    }
    return n > kMaxCells ? "map too large" : nullptr;
}

// The length is split over several words when it does not fit one: 0xffff each time but the last.
void Loader::readStrings(Reader& r) {
    const uint32_t n = r.count(2);
    d.codeRecords.reserve(n);
    for (uint32_t i = 0; i < n && r.ok(); i++) {
        const int off = r.pos();
        int64_t len = 0;
        for (uint16_t w = 0xffff; w == 0xffff && r.ok();) {
            const uint16_t key = uint16_t(r.pos() - d.base_);
            w = r.u16() ^ key;
            len += w;
        }
        d.codeRecords.push_back(StrRec{uint32_t(off), uint32_t(r.pos()), uint32_t(len)});
        r.skip(len);
    }
    if (d.header.version > 0x1d3) r.u32();
}

// ---------------------------------------------------------------- types

TypeRecord Loader::readType(Reader& r) const {
    const int ver = d.header.version, tv = typeVersion(d.header);
    TypeRecord t;
    t.path = r.ref(), t.parent = r.ref(), t.name = r.ref(), t.desc = r.ref(), t.icon = r.ref(), t.iconState = r.ref();
    t.dir = r.u8();
    if (ver > 0x132 && (t.kind = r.u8()) == kLongTypeKind) r.u32();
    t.text = r.ref();
    if (tv > 0x1ed) {
        t.maptext = r.ref(), t.maptextW = r.u16(), t.maptextH = r.u16();
        if (tv > 0x1fb) t.maptextX = r.u16(), t.maptextY = r.u16();
    }
    t.suffix = r.ref();
    t.flags = ver > 0x131 ? r.u32() : r.u8();
    if (ver > 0x131 && tv >= 0x202) t.flags |= uint64_t(r.u32()) << 32;
    t.verbs = r.ref(), t.procs = r.ref(), t.initProc = r.ref(), t.constInit = r.ref(), t.varInit = r.ref();
    if (tv >= 0x202) r.ref();
    if (ver >= 0x10b) t.layer = r.f32();
    if (tv >= 500 && r.u8()) {
        t.transformAt = r.pos();
        r.skip(6 * 4);
    }
    if (tv > 0x1fc && r.u8()) {
        t.colorAt = r.pos();
        r.skip(20 * 4);
    }
    if (ver > 0x131) t.look = r.ref();
    return t;
}

void Loader::loadTypes() {
    d.types.reserve(typeCount);
    d.appearances.reserve(typeCount);
    Reader r(d.raw_, types, d.wide);
    for (uint32_t i = 0; i < typeCount; i++) {
        const int at = r.pos();
        const TypeRecord rec = readType(r);
        Type t;
        t.offset = at;
        t.kind = rec.kind;
        t.pathRef = rec.path, t.parentRef = rec.parent, t.nameRef = rec.name, t.descRef = rec.desc;
        t.verbList = rec.verbs, t.procList = rec.procs, t.initThunk = rec.initProc;
        t.constInit = rec.constInit, t.varInit = rec.varInit;
        t.iconStateRef = rec.iconState;
        t.textRef = rec.text;
        t.dir = rec.dir;
        t.layer = rec.layer;
        t.apprFlags = uint16_t(rec.flags);
        if (rec.kind == 0x01) {
            t.maptextRef = rec.maptext, t.suffixRef = rec.suffix;
            t.maptextW = rec.maptextW, t.maptextH = rec.maptextH;
            t.maptextX = int16_t(rec.maptextX), t.maptextY = int16_t(rec.maptextY);
            t.gender = uint8_t((t.apprFlags >> 6) & 3);
            t.appearanceFlags = uint32_t(rec.flags >> 16) >> 5;
        }
        d.types.push_back(t);
        d.appearances.push_back(appearanceOf(rec));
    }
}

}  // namespace within::dmb
