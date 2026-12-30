// within/dmb tests: framing KATs (narrow and wide), cipher, .rsc, the container's sections, golden digests of the
// canonical dump, and a mutation robustness sweep (run under ASan/UBSan in CI).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <tuple>
#include <sstream>
#include <string>
#include <vector>

#include "bytecode.h"
#include "dmb.h"
#include "dump.h"
#include "rsc.h"
#include "skin.h"

using namespace within::dmb;

static int g_fail = 0, g_checks = 0;
#define CHECK(cond)                                                              \
    do {                                                                         \
        g_checks++;                                                              \
        if (!(cond)) {                                                           \
            g_fail++;                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                        \
    } while (0)

static std::vector<uint8_t> words(std::initializer_list<uint32_t> w, int wb) {
    std::vector<uint8_t> b;
    for (uint32_t x : w)
        for (int i = 0; i < wb; i++) b.push_back(uint8_t(x >> (8 * i)));
    return b;
}

static std::vector<Instr> dis(std::initializer_list<uint32_t> w, int wb) {
    auto b = words(w, wb);
    return disassemble({b.data(), b.size()}, wb);
}

static void testFraming() {
    // narrow: PUSHI16 5 ; PUSHVAR local[0] ; RET ; END
    auto n = dis({0x50, 5, 0x33, 0xffda, 0, 0x12, 0x00}, 2);
    CHECK(n.size() == 4);
    CHECK(n[0].op == 0x50 && n[0].operands == std::vector<uint32_t>{5});
    CHECK(n[1].op == 0x33 && n[1].operands.size() == 2 && n[1].operands[0] == 0xffda);
    CHECK(n[3].op == 0 && !n[3].unknown);

    // wide: the same ISA with u32 words; operands above 0xffff survive
    auto w = dis({0x50, 0x12345, 0x33, 0xffdb, 0x2c048, 0x12, 0x00}, 4);
    CHECK(w.size() == 4);
    CHECK(w[0].operands == std::vector<uint32_t>{0x12345});
    CHECK(w[1].operands.size() == 2 && w[1].operands[1] == 0x2c048);

    // wide opcode word truncates to u16 exactly as a conversion to uint16 does
    auto t = dis({0x10050, 7}, 4);
    CHECK(t.size() == 1 && t[0].op == 0x50 && t[0].operands.size() == 1);

    // PUSHK: number tag 0x2a carries 2 payload words, any other tag 1
    auto k = dis({0x60, 0x2a, 0x3f80, 0x0000, 0x60, 0x06, 0x0011}, 2);
    CHECK(k.size() == 2 && k[0].operands.size() == 3 && k[1].operands.size() == 2);

    // rule: correct framing or Unknown. Out-of-range opcode, truncated var-ref and unknown base all
    // surface as Unknown and advance exactly one word.
    auto u = dis({0x7fff, 0x33, 0x1234, 0x7fff}, 2);
    CHECK(u.size() == 4);
    CHECK(u[0].unknown && u[0].pc == 0);
    CHECK(u[1].unknown && u[1].pc == 1);  // 0x1234 is not a base tag and the next word is no opcode
    CHECK(u[2].unknown && u[3].unknown);
    // ...but a bare cached-object field id followed by a real opcode frames as one operand
    auto bf = dis({0x33, 0x1234, 0x00}, 2);
    CHECK(bf.size() == 2 && !bf[0].unknown && bf[0].operands == std::vector<uint32_t>{0x1234});
    auto tr = dis({0x33}, 2);
    CHECK(tr.size() == 1 && tr[0].unknown);

    // nested obj.field var-ref (0xffdc) frames as one instruction
    auto c = dis({0x33, 0xffdc, 0xffce, 0x0123, 0x00}, 2);
    CHECK(c.size() == 2 && c[0].operands.size() == 3);

    // switch table: [count] count*(tag payload target) [default]
    auto s = dis({0x78, 2, 0x06, 0x10, 5, 0x06, 0x11, 6, 9, 0x00}, 2);
    CHECK(s.size() == 2 && s[0].operands.size() == 8);

    // member call: receiver chain then procId, argCount
    auto m = dis({0x2a, 0xffdf, 0x50, 0x01, 0x00}, 2);
    CHECK(m.size() == 2 && m[0].operands.size() == 3);

    // native proc descriptor cell
    auto np = dis({0x7d01, 0x44, 0x00}, 2);
    CHECK(np.size() == 2 && np[0].operands == std::vector<uint32_t>{0x44});

    CHECK(mnemonic(0x50) == "PUSHI16");
    CHECK(mnemonic(0x7d01) == "NATIVEPROC");
    CHECK(mnemonic(0x09c) == "OP_09c");
}

static void testCipher() {
    // record at absolute offset 10 with base 0: key byte(10), +9 per byte
    std::string plain = "/obj/crate";
    std::vector<uint8_t> buf(10, 0);
    uint8_t k = 10;
    for (char ch : plain) {
        buf.push_back(uint8_t(ch) ^ k);
        k = uint8_t(k + 9);
    }
    CHECK(decryptRecord({buf.data(), buf.size()}, 10, int(plain.size()), 0) == plain);
    // a shebang shifts the keystream base
    std::vector<uint8_t> b2(20, 0);
    k = uint8_t(14 - 4);
    for (char ch : plain) {
        b2.push_back(uint8_t(ch) ^ k);
        k = uint8_t(k + 9);
    }
    CHECK(decryptRecord({b2.data(), b2.size()}, 20, int(plain.size()), 10) == plain);
}

static void put32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; i++) v.push_back(uint8_t(x >> (8 * i)));
}

static void testRsc() {
    auto rec = [](const std::string& name, uint32_t id, const std::string& data) {
        std::vector<uint8_t> r;
        uint32_t total = 0x16 + uint32_t(name.size()) + 1 + uint32_t(data.size());
        put32(r, total - 5);
        r.push_back(1);
        r.push_back(3);
        put32(r, id);
        put32(r, 111);
        put32(r, 222);
        put32(r, uint32_t(data.size()));
        for (char c : name) r.push_back(uint8_t(c));
        r.push_back(0);
        for (char c : data) r.push_back(uint8_t(c));
        return r;
    };
    auto a = rec("a.dmi", 0xdeadbeef, "AAAA"), b = rec("s/b.ogg", 0x01020304, "BB");
    std::vector<uint8_t> buf = a;
    buf.insert(buf.end(), b.begin(), b.end());
    RscArchive ar = parseRscArchive({buf.data(), buf.size()});
    CHECK(ar.error == RscError::None && ar.records.size() == 2);
    CHECK(ar.records[0].id == 0xdeadbeef && ar.records[0].name == "a.dmi" && ar.records[0].length == 4);
    CHECK(ar.records[1].mtime == 111 && ar.records[1].mtime2 == 222);
    std::string err;
    auto r = Rsc::parse({buf.data(), buf.size()}, &err);
    CHECK(r && r->buildSig == 0x01020304 && r->resources[0].kind == "icon" && r->resources[1].kind == "sound");

    // a corrupt middle record is stubbed and parsing resumes at the next consistent record
    auto bad = rec("bad.dmi", 7, "XXXXXXXX");
    bad[0] ^= 0x55;
    std::vector<uint8_t> mix = a;
    mix.insert(mix.end(), bad.begin(), bad.end());
    mix.insert(mix.end(), b.begin(), b.end());
    mix.insert(mix.end(), a.begin(), a.end());
    RscArchive ar2 = parseRscArchive({mix.data(), mix.size()});
    CHECK(ar2.error == RscError::None && ar2.records.size() == 4);
    CHECK(ar2.records[1].name == "bad.dmi" && ar2.records[1].length == 0);

    CHECK(parseRscArchive({}).error == RscError::Short);
    std::vector<uint8_t> trunc(buf.begin(), buf.begin() + 20);
    CHECK(parseRscArchive({trunc.data(), trunc.size()}).error == RscError::Short);
}

static void testEncode() {
    // the string region's keystream: encode, then decode with the loader's own decryptor
    std::vector<EncStringRecord> recs = {{7, "/obj/crate"}, {9, "name"}, {0, ""}};
    int end = 0;
    auto enc = encodeStringTable(recs, 100, &end);
    CHECK(end == 100 + 2 + 10 + 2 + 4 + 2);
    std::vector<uint8_t> img(100, 0);
    img.insert(img.end(), enc.begin(), enc.end());
    CHECK(decryptRecord({img.data(), img.size()}, 102, 10, 0) == "/obj/crate");
    CHECK(decryptRecord({img.data(), img.size()}, 114, 4, 0) == "name");
    CHECK(encryptByte(0x41, 0x100) == 0x41 && encryptByte(0x41, 3) == (0x41 ^ 3));
    CHECK(kMouseEventFlagClick == 4 && kMouseEventFlag2MouseWheel == 2 && kMouseEventFlagHover == 0x02000000);
}

struct FakeMap {
    uint16_t x = 0, y = 0;
    std::vector<uint32_t> prefabs;                          // the path ordinal of each
    std::vector<std::pair<uint16_t, uint32_t>> placements;  // cells on from the one before, prefab
};

// A complete file with one type, one string and the given map and resource references.
static std::vector<uint8_t> fakeWorld(bool wide, int nres, const FakeMap& map = {}) {
    const std::string h = "world bin v516\nmin compatibility v516 516\n";
    std::vector<uint8_t> v(h.begin(), h.end());
    auto put = [&](uint64_t x, int n) {
        for (int i = 0; i < n; i++) v.push_back(uint8_t(x >> (8 * i)));
    };
    auto ref = [&](uint32_t x) { put(x, wide ? 4 : 2); };
    auto none = [&](int n) {
        while (n-- > 0) ref(0xffff);
    };
    put(0x140 | (wide ? 0x40000000u : 0), 4);
    put(map.x, 2), put(map.y, 2), put(map.x ? 1 : 0, 2);
    for (int left = map.x * map.y; left > 0; left -= 255) none(3), put(uint64_t(std::min(left, 255)), 1);
    put(6, 4);
    ref(1);  // types
    ref(0), none(5), put(2, 1), put(1, 1), none(2), put(32, 2), put(32, 2), put(0, 4), none(1);
    put(0, 8), none(6), put(0, 4), put(0, 2), none(1);
    ref(0);  // mob types
    ref(1);  // strings
    const std::string path = "/turf";
    put(path.size() ^ (v.size() & 0xffff), 2);
    const size_t at = v.size();
    for (size_t i = 0; i < path.size(); i++) put(uint8_t(path[i]) ^ uint8_t(at + 9 * i), 1);
    put(0, 4);
    ref(1), put(1, 2), ref(7);  // lists
    ref(0), ref(0), put(0, 4), ref(0);
    ref(uint32_t(map.prefabs.size()));
    for (uint32_t t : map.prefabs) put(9, 1), put(t, 4), none(1);
    put(map.placements.size(), 4);
    for (auto [skip, prefab] : map.placements) put(skip, 2), ref(prefab);
    none(7), put(100, 4), none(2), put(0, 4), put(0, 5);  // the world
    none(1), put(0, 2), put(5, 2), none(2), put(0, 8), put(0, 2), none(4), ref(2), put(32, 2), put(48, 2), put(0, 2);
    ref(uint32_t(nres));
    for (int i = 0; i < nres; i++) put(0x1000 + uint32_t(i), 4), put(3, 1);
    return v;
}

static void testContainer() {
    std::string err;
    for (bool wide : {false, true}) {
        const FakeMap map{3, 1, {0, 0}, {{0, 0}, {0, 1}, {1, 0xffff}, {0, 1}, {1, 0}, {0, 0}}};
        const auto raw = fakeWorld(wide, 3, map);
        auto d = Dmb::parseOwned(raw, &err);
        CHECK(d != nullptr);
        if (!d) continue;
        CHECK(d->wide == wide);
        CHECK(d->header.version == 516 && d->header.minBuild == 516);
        CHECK(d->resourceRefs.size() == 3);
        CHECK(d->resourceRefs[2].resId == 0x1002 && d->resourceRefs[2].kind == 3);
        CHECK(d->world.skin == 2 && d->world.iconW == 32 && d->world.iconH == 48 && d->world.viewW == 11);
        CHECK(d->types.size() == 1 && d->typePath(d->types[0]) == "/turf");
        CHECK(d->map.tiles.size() == 3);
        CHECK(d->map.placements.size() == 5);  // more than cells, and without the entry that only bridges a gap
        CHECK(d->map.placements.size() == 5 && d->map.placements[2].x == 2 && d->map.placements[4].x == 3);
        // Every shorter file is refused, a longer one is not.
        for (size_t n = 0; n < raw.size(); n++) CHECK(!Dmb::parse({raw.data(), n}, &err));
        auto more = raw;
        more.insert(more.end(), 10, 0xee);
        CHECK(Dmb::parseOwned(more, &err) != nullptr);
        FakeMap past = map, unknown = map;
        past.placements.push_back({1, 0});
        CHECK(!Dmb::parseOwned(fakeWorld(wide, 3, past), &err));
        unknown.placements.push_back({0, 2});
        CHECK(!Dmb::parseOwned(fakeWorld(wide, 3, unknown), &err));
        auto none = Dmb::parseOwned(fakeWorld(wide, 0), &err);
        CHECK(none && none->map.tiles.empty() && none->map.placements.empty());
    }
    CHECK(Dmb::parseOwned(std::vector<uint8_t>{'x'}, &err) == nullptr);
    std::string bad = "world bin v516\nmin compat\n";
    CHECK(Dmb::parseOwned(std::vector<uint8_t>(bad.begin(), bad.end()), &err) == nullptr);
}

static std::vector<std::string> g_worlds;  // what the mutation sweep starts from

// The worlds of tests/data, which the sweep below starts from.
static void testGolden() {
    for (const auto& e : std::filesystem::directory_iterator(WITHIN_DMB_DATA))
        if (e.path().extension() == ".dmb") g_worlds.push_back(e.path().string());
    std::sort(g_worlds.begin(), g_worlds.end());
    CHECK(!g_worlds.empty());
}

// Deterministic byte-flip sweep: no input may crash or trip a sanitizer.
static void testMutation() {
    uint64_t rng = 0x9e3779b97f4a7c15ull;
    auto next = [&]() {
        rng ^= rng << 13;
        rng ^= rng >> 7;
        rng ^= rng << 17;
        return rng;
    };
    int runs = 0;
    for (size_t wi = 0; wi < g_worlds.size() && wi < 120; wi++) {
        std::ifstream f(g_worlds[wi], std::ios::binary);
        std::vector<uint8_t> base((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (base.size() < 200) continue;
        for (int m = 0; m < 8; m++) {
            auto v = base;
            int flips = 1 + int(next() % 8);
            for (int k = 0; k < flips; k++) v[next() % v.size()] ^= uint8_t(next());
            if (m >= 6) v.resize(v.size() - size_t(next() % (v.size() / 2)));
            std::string err;
            auto d = Dmb::parseOwned(std::move(v), &err);
            if (d) { (void)dumpDmb(*d, true); }
            runs++;
        }
    }
    std::printf("mutation: %d mutated worlds parsed and dumped without a fault\n", runs);
    CHECK(runs > 0);
}

static int typeOrdOf(const Dmb& d, const std::string& path) {
    const Type* t = d.typeByPath(path);
    return t ? int(t - d.types.data()) : -1;
}

// Narrow worlds with a 90,000 tile map and with ten types sharing one declaration list. tests/gen_bigmap.py and tests/data/declshare.dme are the sources.
static std::map<std::string, const TypeVar*> initsOf(const Dmb& d, const char* path) {
    std::map<std::string, const TypeVar*> m;
    const int t = typeOrdOf(d, path);
    CHECK(t >= 0);
    if (t >= 0)
        for (const TypeVar* v : d.typeVarInits(t)) m[v->name] = v;
    return m;
}

using InitMap = std::map<std::string, const TypeVar*>;
static bool isNum(const InitMap& m, const char* k, float v) {
    auto it = m.find(k);
    return it != m.end() && it->second->kind == VarKind::Number && it->second->num == v;
}
static bool isStr(const InitMap& m, const char* k, const char* v) {
    auto it = m.find(k);
    return it != m.end() && it->second->kind == VarKind::String && it->second->str == v;
}

static std::vector<std::string> declNames(const Dmb& d, const char* path) {
    std::vector<std::string> names;
    for (auto& v : d.typeVarDecls(typeOrdOf(d, path))) names.push_back(v.name);
    return names;
}

static void testNarrowWorlds() {
    using Names = std::vector<std::string>;
    std::string err;
    auto big = Dmb::load(std::string(WITHIN_DMB_DATA) + "/bigmap.dmb", &err);
    CHECK(big);
    if (big) {
        CHECK(big->map.maxX == 300 && big->map.maxY == 300);
        CHECK(big->varInits.size() > 100 && big->varInits.size() < 400);  // the real array, not the map's 27,000
        CHECK(!big->varInits.empty() && big->varInits[0].name == "NORTH");
        auto h = initsOf(*big, "/datum/hold");
        CHECK(h.size() == 3 && isStr(h, "name", "h") && isNum(h, "a", 1) && isNum(h, "b", 2));
        auto h3 = initsOf(*big, "/datum/h3");
        CHECK(h3.size() == 3 && isNum(h3, "a", 3) && isNum(h3, "b", 4));
        CHECK((declNames(*big, "/datum/h3") == Names{"name", "a", "b"}));
    }
    auto sh = Dmb::load(std::string(WITHIN_DMB_DATA) + "/declshare.dmb", &err);
    CHECK(sh);
    if (sh) {
        for (int i = 0; i < 10; i++) {
            const std::string path = "/datum/t" + std::to_string(i);
            CHECK((declNames(*sh, path.c_str()) == Names{"x", "y"}));
            auto m = initsOf(*sh, path.c_str());
            CHECK(m.size() == 2 && isNum(m, "x", 1) && isNum(m, "y", 2));
        }
        std::map<std::string, uint16_t> fl;
        for (auto& v : sh->typeVarDecls(typeOrdOf(*sh, "/datum/oddA"))) fl[v.name] = v.flags;
        CHECK(fl.size() == 3 && fl["p"] == 0 && fl["q"] == kVarDeclTmp && fl["r"] == (kVarDeclGlobal | kVarDeclConst));
        auto a = initsOf(*sh, "/datum/oddA");
        CHECK(a.size() == 3 && isNum(a, "p", 10) && isNum(a, "q", 20) && isNum(a, "r", 30));
        auto b = initsOf(*sh, "/datum/oddB");
        CHECK(b.size() == 1 && isStr(b, "z", "zed"));
    }
}

// More of them: maps either side of the 90,000 tile case (gen_bigmap.py 245 245 and
// 346 346), one var-bearing type (300 300 1) and 200 identical ones (20 20 200).
static void testNarrowBoundaries() {
    using Names = std::vector<std::string>;
    struct W {
        const char* file;
        int w, h, types;
    };
    for (const W& c : {W{"bound_60k.dmb", 245, 245, 0}, W{"bound_120k.dmb", 346, 346, 0},
                       W{"bound_one.dmb", 300, 300, 1}, W{"bound_manysmall.dmb", 20, 20, 200}}) {
        std::string err;
        auto d = Dmb::load(std::string(WITHIN_DMB_DATA) + "/" + c.file, &err);
        CHECK(d);
        if (!d) continue;
        CHECK(d->map.maxX == c.w && d->map.maxY == c.h);
        CHECK(d->varInits.size() > 100 && d->varInits.size() < 400);
        CHECK(!d->varInits.empty() && d->varInits[0].name == "NORTH");
        auto check = [&](const std::string& path, const char* name, int a, int b) {
            CHECK((declNames(*d, path.c_str()) == Names{"name", "a", "b"}));
            auto m = initsOf(*d, path.c_str());
            CHECK(m.size() == 3 && isStr(m, "name", name) && isNum(m, "a", float(a)) && isNum(m, "b", float(b)));
        };
        if (c.types == 0) {
            check("/datum/hold", "h", 1, 2);
            check("/datum/h3", "h3", 3, 4);
        } else {
            for (int i = 0; i < c.types; i++) check("/datum/n" + std::to_string(i), "h", 1, 2);
        }
    }
}

// The world record: world.mob indexes the mob table, and view is a radius or two sizes.
static void testWorldRecord() {
    struct Want {
        const char* file;
        int minVersion;
        const char* name;
        int fps, viewW, viewH;
        const char* mob;
        const char* turf;
    };
    for (const Want& c : {Want{"worldmob.dmb", 514, "worldmob", 10, 11, 11, "/mob/lobby", "/turf/floor"},
                          Want{"worldrec515.dmb", 515, "rec515", 25, 7, 7, "/mob/p", "/turf/floor"},
                          Want{"worldview.dmb", 514, "wview", 25, 8, 6, "/mob/lobby", "/turf/floor"}}) {
        std::string err;
        auto d = Dmb::load(std::string(WITHIN_DMB_DATA) + "/" + c.file, &err);
        CHECK(d);
        if (!d) continue;
        const WorldRecord& w = d->world;
        CHECK(d->header.minVersion == c.minVersion);
        CHECK(w.name == c.name);
        CHECK(w.fps == c.fps && w.viewW == c.viewW && w.viewH == c.viewH);
        CHECK(w.mobPath == c.mob);
        CHECK(w.turfPath == c.turf);
    }
}

int main() {
    testFraming();
    testCipher();
    testRsc();
    testEncode();
    testContainer();
    testGolden();
    testMutation();
    testNarrowWorlds();
    testNarrowBoundaries();
    testWorldRecord();
    std::printf("%d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
