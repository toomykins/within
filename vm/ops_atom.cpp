// The map-facing opcodes: locate, range, view, block, the get_* family and the class predicates.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "opcodes.h"
#include "ops.h"

namespace within::vm {

namespace {

constexpr int N = 1, S = 2, E = 4, W = 8, UP = 16, DOWN = 32;

// The turf an atom stands on: a turf is its own; a movable's loc chain ends on one; an area has none.
Atom* turfOf(Interp& in, Atom* a) {
    for (int guard = 0; a && guard < 64; ++guard, a = a->loc)
        if (a->tag() == Tag::Turf) return a;
    (void)in;
    return nullptr;
}

bool xyzOf(Interp& in, const Value& v, int& x, int& y, int& z) {
    Atom* a = in.atomOf(v);
    Value under;
    if (!a && isPixloc(in, v) && pixlocGet(in, v, "loc", under)) a = in.atomOf(under);
    Atom* t = a ? turfOf(in, a) : nullptr;
    if (!t) return false;
    in.coordsOf(t, x, y, z);
    return true;
}

int dirBetween(int ax, int ay, int bx, int by) {
    int d = 0;
    if (bx > ax)
        d |= E;
    else if (bx < ax)
        d |= W;
    if (by > ay)
        d |= N;
    else if (by < ay)
        d |= S;
    return d;
}

void dirDelta(int dir, int& dx, int& dy) {
    dx = dy = 0;
    if (dir & E)
        dx = 1;
    else if (dir & W)
        dx = -1;
    if (dir & N)
        dy = 1;
    else if (dir & S)
        dy = -1;
}

// The tiles a view reaches either side of its centre on each axis. dist and distY are the larger side, which
// size the sight bitmap; an even "WxH" view reaches one tile further to the left and below than to the right
// and above.
struct ViewOpts {
    int dist = 5, distY = 5, cx = 0, cy = 0, cz = 0;
    int loX = 5, hiX = 5, loY = 5, hiY = 5;
    Atom* center = nullptr;
    bool ok = false;
    bool badSize = false;  // a text that is no "WxH"
    bool sized = false;    // the call names a size
    bool client = false;   // given a client: its view and its eye count, and its own mob is not listed
    bool reaches(int dx, int dy) const { return dx >= -loX && dx <= hiX && dy >= -loY && dy <= hiY; }
    bool aside() const { return loX < 0 || hiX < 0 || loY < 0 || hiY < 0; }      // the middle is not in the rectangle
    bool apart() const { return loX < -1 || hiX < -1 || loY < -1 || hiY < -1; }  // nor next to it
    void settle() {
        loX = std::max(loX, 0), hiX = std::max(hiX, 0), loY = std::max(loY, 0), hiY = std::max(hiY, 0);
        dist = std::max(loX, hiX), distY = std::max(loY, hiY);
    }
};

bool parseViewSpec(const std::string& s, int& w, int& h) {
    size_t i = s.find_first_of("xX");
    if (i == std::string::npos || i == 0 || i + 1 >= s.size()) return false;
    w = std::atoi(s.substr(0, i).c_str()), h = std::atoi(s.substr(i + 1).c_str());
    return w > 0 && h > 0;
}

void worldExtent(Interp& in, ViewOpts& o) {
    o.loX = o.hiX = o.loY = o.hiY = 5;
    Value v = in.worldVar(in.prog.nm.view);
    if (v.isNumber() && v.num() > 0) {
        o.loX = o.hiX = o.loY = o.hiY = int(v.num());
        return;
    }
    int w = 0, h = 0;
    if (v.isString() && parseViewSpec(std::string(v.str()->view()), w, h)) {
        o.loX = w / 2, o.hiX = w - 1 - w / 2;
        o.loY = h / 2, o.hiY = h - 1 - h / 2;
        return;
    }
    const auto& wr = in.prog.dmb.world;
    if (wr.worldView > 0) o.loX = o.hiX = o.loY = o.hiY = wr.worldView;
}

// Slots of the vars that decide what is seen: /atom's, which every atom keeps, and /mob's.
struct SightSlots {
    const Program* prog = nullptr;
    uint16_t invisibility = 0, luminosity = 0, sight = 0, seeInvisible = 0, seeInDark = 0;
    uint16_t infra = 0, seeInfrared = 0;
};

const SightSlots& sightSlots(Interp& in) {
    static thread_local SightSlots c;
    if (c.prog == &in.prog) return c;
    auto slot = [&](const char* type, const char* name) {
        const int t = in.prog.typeByPath(type);
        const DmString* n = in.heap.strings().find(name);
        return t >= 0 && n ? in.prog.types[size_t(t)]->ot->slotOf(n) : ObjType::kNoSlot;
    };
    c.invisibility = slot("/atom", "invisibility"), c.luminosity = slot("/atom", "luminosity");
    c.sight = slot("/mob", "sight"), c.seeInvisible = slot("/mob", "see_invisible");
    c.seeInDark = slot("/mob", "see_in_dark");
    c.infra = slot("/atom/movable", "infra_luminosity"), c.seeInfrared = slot("/mob", "see_infrared");
    c.prog = &in.prog;
    return c;
}

int intAt(const Atom* a, uint16_t slot) {
    if (slot == ObjType::kNoSlot) return 0;
    const Value& v = a->peek(slot);
    return v.isNumber() ? int(v.num()) : 0;
}

constexpr int kBlind = 0x01, kSeeMobs = 0x04, kSeeObjs = 0x08, kSeeTurfs = 0x10, kSeeSelf = 0x20, kSeeThru = 0x200;
constexpr int kSeeAll = kSeeMobs | kSeeObjs | kSeeTurfs;
constexpr int kNeverSeen = 100;  // what is more invisible than this is listed only for a mob that sees invisibility 101

// How invisible a thing of each kind may be and still be listed. The sight flags reveal their kind.
struct Unseen {
    int turf = kNeverSeen, obj = kNeverSeen, mob = kNeverSeen;
    Unseen() = default;
    Unseen(int seeInvisible, int sight) {
        const int flagged = std::max(seeInvisible, kNeverSeen);
        turf = sight & kSeeTurfs ? flagged : seeInvisible;
        obj = sight & kSeeObjs ? flagged : seeInvisible;
        mob = sight & kSeeMobs ? flagged : seeInvisible;
    }
};

Value clientVar(Interp& in, const Value& c, const char* name) {
    const DmString* n = in.heap.strings().find(name);
    const uint16_t slot = n ? c.datum()->type()->slotOf(n) : ObjType::kNoSlot;
    return slot == ObjType::kNoSlot ? Value() : c.datum()->get(slot);
}

ViewOpts resolveView(Interp& in, Frame& f, const Value& a, const Value& b) {
    ViewOpts o;
    worldExtent(in, o);
    Atom* center = nullptr;
    const Value* client = nullptr;
    bool nothing = false;  // a size below one tile
    for (const Value* v : {&a, &b}) {
        int w = 0, h = 0;
        if (v->isNumber())
            o.loX = o.hiX = o.loY = o.hiY = int(v->num()), o.sized = true;
        else if (v->isString() && std::sscanf(std::string(v->str()->view()).c_str(), "%dx%d", &w, &h) == 2)
            o.loX = w / 2, o.hiX = w - 1 - w / 2, o.loY = h / 2, o.hiY = h - 1 - h / 2, o.sized = true;
        else if (v->isString() || v->isList())
            o.badSize = true;
        else if (v->isHeap() && v->tag() == Tag::Client)
            client = v;
        if (o.hiX < 0 || o.hiY < 0 || o.loX < 0 || o.loY < 0 || (v->isString() && (w <= 0 || h <= 0))) nothing = true;
        if (Atom* at = in.atomOf(*v)) center = at;
    }
    if (client) {
        if (center) o.badSize = true;
        o.client = true;
        center = in.atomOf(clientVar(in, *client, "mob"));
    } else if (!center) {
        center = in.atomOf(f.usr);
    }
    if (!center) return o;
    o.center = center;
    Atom* t = turfOf(in, center);
    if (!t || nothing) return o;
    in.coordsOf(t, o.cx, o.cy, o.cz);
    o.settle();
    o.ok = true;
    return o;
}

// view(), oview(), range() and orange() given a client look around its eye, as far as its own view unless a size is
// given. A client whose mob is inside something, or that has no eye, looks from the mob.
void lookFromEye(Interp& in, ViewOpts& o, const Value& a, const Value& b) {
    const Value& c = a.isHeap() && a.tag() == Tag::Client ? a : b;
    if (!o.sized) {
        const Value v = clientVar(in, c, "view");
        int w = 0, h = 0;
        if (v.isNumber() && v.num() >= 0)
            o.loX = o.hiX = o.loY = o.hiY = int(v.num());
        else if (v.isString() && parseViewSpec(std::string(v.str()->view()), w, h))
            o.loX = w / 2, o.hiX = w - 1 - w / 2, o.loY = h / 2, o.hiY = h - 1 - h / 2;
        o.settle();
    }
    if (!o.center || !o.center->loc || o.center->loc->tag() != Tag::Turf) return;
    Atom* eye = in.atomOf(clientVar(in, c, "eye"));
    Atom* t = eye ? turfOf(in, eye) : nullptr;
    if (!t) return;
    const int mx = o.cx, my = o.cy;
    in.coordsOf(t, o.cx, o.cy, o.cz);
    const Value p = clientVar(in, c, "perspective");
    if (p.isNumber() && (int(p.num()) & 1)) return;
    // Seen by the mob: the walk starts there and stays within the tiles around the eye.
    o.loX -= o.cx - mx, o.hiX += o.cx - mx, o.loY -= o.cy - my, o.hiY += o.cy - my;
    o.cx = mx, o.cy = my;
    o.dist = std::max(o.loX, o.hiX), o.distY = std::max(o.loY, o.hiY);
}

bool opaqueAt(Interp& in, Atom* t) {
    if (!in.opacityName.isString())
        if (DmString* s = in.heap.strings().find("opacity")) in.opacityName = Value::of(s);
    const DmString* name = in.opacityName.isString() ? in.opacityName.str() : nullptr;
    auto op = [&](Atom* a) {
        uint16_t s = a->type()->slotOf(name);
        if (in.opqVerify && s != Datum::watchSlot && Datum::watchSlot != 0xffff) {
            ++in.opqMismatches;
            std::fprintf(stderr, "sight cache: %s keeps opacity in slot %d, not %d\n",
                         in.typePath(Value::of(a)).c_str(), int(s), int(Datum::watchSlot));
        }
        return s != ObjType::kNoSlot && truthy(a->get(s));
    };
    if (op(t)) return true;
    if (List* c = in.contentsOf(t, false))
        for (const Value& v : *c)
            if (Atom* m = in.atomOf(v); m && m->loc == t && in.prog.types[m->vmFlags]->movable && op(m)) return true;
    return false;
}

// opaqueAt through the tile cache (Interp::opqTile). Every atom keeps opacity in the slot /atom gave it, the one
// Datum watches.
bool tileOpaque(Interp& in, Atom* t) {
    const uint32_t tile = t->tile;
    if (!tile || tile > in.gridSize()) return opaqueAt(in, t);
    if (Datum::watchSlot == 0xffff) {
        if (!in.opacityName.isString())
            if (DmString* s = in.heap.strings().find("opacity")) in.opacityName = Value::of(s);
        uint16_t s = in.opacityName.isString() ? t->type()->slotOf(in.opacityName.str()) : ObjType::kNoSlot;
        if (s == ObjType::kNoSlot) return opaqueAt(in, t);
        Datum::watchSlot = s;
        ++Datum::watchEpoch;
    }
    if (in.opqTile.size() != in.gridSize() || in.opqWindow != Datum::watchEpoch >> 30) {
        in.opqTile.assign(in.gridSize(), 0);
        in.opqWindow = Datum::watchEpoch >> 30;
    }
    uint32_t& c = in.opqTile[tile - 1];
    const uint32_t now = uint32_t(Datum::watchEpoch & 0x3fffffffu) << 2;
    if ((c & ~3u) != now || !(c & 3)) {
        c = now | (opaqueAt(in, t) ? 2 : 1);
        return (c & 3) == 2;
    }
    if (in.opqVerify && ((c & 3) == 2) != opaqueAt(in, t)) {
        ++in.opqMismatches;
        int x, y, z;
        in.coordsOf(t, x, y, z);
        std::fprintf(stderr, "sight cache mismatch at %d,%d,%d: cached %d\n", x, y, z, int(c & 3));
        c = 0;
        return opaqueAt(in, t);
    }
    return (c & 3) == 2;
}

// The light a tile gives off: 1 lights the tile itself, L lights L-1 tiles around it.
int luminosityAt(Interp& in, Atom* t, uint16_t slot) {
    int lum = intAt(t, slot);
    if (List* c = in.contentsOf(t, false))
        for (const Value& v : *c)
            if (Atom* m = in.atomOf(v); m && m->loc == t && in.prog.types[m->vmFlags]->movable)
                lum = std::max(lum, intAt(m, slot));
    return lum;
}

// luminosityAt through the tile cache (Interp::lumTile), up to 254.
int tileLuminosity(Interp& in, Atom* t, uint16_t slot) {
    const uint32_t tile = t->tile;
    if (!tile || tile > in.gridSize() || slot == ObjType::kNoSlot) return luminosityAt(in, t, slot);
    if (Datum::lightSlot != slot) Datum::lightSlot = slot, ++Datum::watchEpoch;
    const uint64_t epoch = Datum::watchEpoch;
    if (in.lumTile.size() != in.gridSize() || in.lumWindow != epoch >> 24) {
        in.lumTile.assign(in.gridSize(), 0);
        in.lumWindow = epoch >> 24;
    }
    uint32_t& c = in.lumTile[tile - 1];
    const uint32_t now = uint32_t(epoch & 0xffffff) << 8;
    if ((c & ~0xffu) != now || !(c & 0xff))
        c = now | uint32_t(std::clamp(luminosityAt(in, t, slot), 0, 254) + 1);
    else if (in.opqVerify && int(c & 0xff) - 1 != std::clamp(luminosityAt(in, t, slot), 0, 254)) {
        ++in.opqMismatches;
        std::fprintf(stderr, "light cache mismatch at tile %u: cached %d\n", tile, int(c & 0xff) - 1);
        c = 0;
        return luminosityAt(in, t, slot);
    }
    return int(c & 0xff) - 1;
}

struct SightGrid {
    int w = 0, h = 0, stride = 0;
    std::vector<int16_t> vis, diag, lamp;
    std::vector<uint8_t> state;  // 0 no tile, 1 open, 2 opaque
    size_t at(const ViewOpts& o, int dx, int dy) const {
        return size_t(dy + o.loY + 1) * size_t(stride) + size_t(dx + o.loX + 1);
    }
    bool sees(const ViewOpts& o, int dx, int dy) const { return vis[at(o, dx, dy)] != 0; }
};

void spreadLight(Interp& in, const ViewOpts& o, SightGrid& g, const int* around, int seeInDark, uint16_t slot) {
    const int most = g.w + g.h;
    int highest = 0;
    g.lamp.assign(g.vis.size(), 0);
    for (int dy = -o.loY; dy <= o.hiY; ++dy)
        for (int dx = -o.loX; dx <= o.hiX; ++dx) {
            const size_t i = g.at(o, dx, dy);
            if (!g.state[i]) continue;
            int lum = tileLuminosity(in, in.turfAt(o.cx + dx, o.cy + dy, o.cz), slot);
            if (!dx && !dy) lum = std::max(lum, seeInDark);
            g.lamp[i] = int16_t(std::clamp(lum, 0, most));
            highest = std::max(highest, int(g.lamp[i]));
        }
    for (int level = highest; level >= 2; --level)
        for (size_t i = 0; i < g.lamp.size(); ++i) {
            if (g.lamp[i] != level) continue;
            for (int k = 0; k < 8; ++k) {
                const size_t n = size_t(ptrdiff_t(i) + around[k]);
                if (g.state[n] == 1)
                    g.lamp[n] = std::max(g.lamp[n], int16_t(level - 1));
                else if (g.state[n] == 2 && g.vis[i])
                    g.lamp[n] = std::max(g.lamp[n], int16_t(1));
            }
        }
}

const SightGrid& sightMap(Interp& in, const ViewOpts& o, bool lit, int seeInDark = 0, bool through = false) {
    static thread_local SightGrid grids[2];  // one for each of `lit`, so that both can be in use
    SightGrid& g = grids[lit];
    g.w = o.loX + o.hiX + 1, g.h = o.loY + o.hiY + 1, g.stride = g.w + 2;
    const size_t cells = size_t(g.stride) * size_t(g.h + 2);
    g.vis.assign(cells, 0), g.state.assign(cells, 0);
    bool blocked = o.aside();
    for (int dy = -o.loY; dy <= o.hiY; ++dy)
        for (int dx = -o.loX; dx <= o.hiX; ++dx)
            if (Atom* t = in.turfAt(o.cx + dx, o.cy + dy, o.cz)) {
                const bool opaque = !through && tileOpaque(in, t);
                g.state[g.at(o, dx, dy)] = opaque ? 2 : 1;
                blocked = blocked || (opaque && (dx || dy));
            }
    const int st = g.stride;
    const int around[8] = {-st - 1, -st, -st + 1, -1, 1, st - 1, st, st + 1};
    if (!blocked) {
        for (size_t i = 0; i < cells; ++i) g.vis[i] = g.state[i] != 0;
    } else {
        auto next = [&](const std::vector<int16_t>& v, size_t i, int d) {
            for (int k : around)
                if (v[size_t(ptrdiff_t(i) + k)] == d) return true;
            return false;
        };
        g.diag.assign(cells, 0);
        const int farX = o.dist, farY = o.distY;
        for (int d = 1; d <= std::max(farX, farY); ++d)
            for (int dy = -std::min(d, o.loY); dy <= std::min(d, o.hiY); ++dy)
                for (int dx = -d; dx <= d; dx += std::abs(dy) == d ? 1 : 2 * d) {
                    if (!o.reaches(dx, dy)) continue;
                    const size_t i = g.at(o, dx, dy);
                    if (d == 1 || next(g.diag, i, d - 1)) g.diag[i] = g.state[i] == 2 ? -1 : int16_t(d);
                }
        for (int d = 1; d <= farX + farY; ++d)
            for (int dx = -std::min(d, o.loX); dx <= std::min(d, o.hiX); ++dx) {
                const int up = d - std::abs(dx);
                for (int dy = -up; dy <= up; dy += up ? 2 * up : 1) {
                    if (!o.reaches(dx, dy)) continue;
                    const size_t i = g.at(o, dx, dy);
                    if (!g.state[i] || !(d == 1 || next(g.vis, i, d - 1))) continue;
                    if (g.state[i] == 2)
                        g.vis[i] = -1;
                    else if (g.diag[i])
                        g.vis[i] = int16_t(d);
                }
            }
        if (const size_t c = g.at(o, 0, 0); g.state[c]) g.vis[c] = 1;
    }
    if (lit) {
        const SightSlots& sl = sightSlots(in);
        const Atom* area = nullptr;  // the last one looked at, and whether it is lit
        bool areaLit = false, spread = false;
        for (int dy = -o.loY; dy <= o.hiY; ++dy)
            for (int dx = -o.loX; dx <= o.hiX; ++dx) {
                const size_t i = g.at(o, dx, dy);
                if (!g.vis[i]) continue;
                Atom* t = in.turfAt(o.cx + dx, o.cy + dy, o.cz);
                if (t->loc != area) area = t->loc, areaLit = area && intAt(area, sl.luminosity) > 0;
                if (areaLit) continue;
                if (!spread) spreadLight(in, o, g, around, seeInDark, sl.luminosity), spread = true;
                if (g.lamp[i] <= 0) g.vis[i] = 0;
            }
    }
    if (!blocked) return g;
    // Ring by ring outward, each from what was seen before it.
    static thread_local std::vector<size_t> found;
    for (int d = 0; d <= std::max(o.dist, o.distY); ++d) {
        found.clear();
        for (int dy = -std::min(d, o.loY); dy <= std::min(d, o.hiY); ++dy)
            for (int dx = -d; dx <= d; dx += std::abs(dy) == d ? 1 : 2 * d) {
                if (!o.reaches(dx, dy)) continue;
                const size_t i = g.at(o, dx, dy);
                if (g.state[i] != 2 || g.vis[i]) continue;
                auto seen = [&](int by) { return g.vis[size_t(ptrdiff_t(i) + by)] != 0; };
                auto wall = [&](int by) { return seen(by) && g.state[size_t(ptrdiff_t(i) + by)] == 2; };
                auto corner = [&](int x, int y) { return seen(x + y) && !wall(x + y) && wall(x) && wall(y); };
                if ((seen(-1) && seen(1)) || (seen(-st) && seen(st)) || corner(1, st) || corner(1, -st) ||
                    corner(-1, -st) || corner(-1, st))
                    found.push_back(i);
            }
        for (size_t i : found) g.vis[i] = -1;
    }
    return g;
}

// The kinds of atom a loop's class mask names.
constexpr uint32_t kMobs = 0x1, kObjs = 0x2, kTurfs = 0x20, kAreas = 0x100, kAtoms = kMobs | kObjs | kTurfs | kAreas;

uint32_t kindOf(Tag t) {
    return t == Tag::Obj ? kObjs : t == Tag::Mob ? kMobs : t == Tag::Turf ? kTurfs : t == Tag::Area ? kAreas : 0;
}

// What a loop goes over, filled as a list is.
struct LoopItems {
    std::vector<Value>& v;
    void append(const Value& x) { v.push_back(x); }
    void insert(uint32_t i, const Value& x) { v.insert(v.begin() + i, x); }
    uint32_t size() const { return uint32_t(v.size()); }
    int64_t indexOf(const Value& x) const {
        for (size_t i = 0; i < v.size(); ++i)
            if (v[i].bits() == x.bits()) return int64_t(i);
        return -1;
    }
};

// One view(), oview(), range() or orange(), written to a List or to LoopItems.
template <class Out>
struct Rings {
    Interp& in;
    Out& out;
    const ViewOpts& o;
    const bool los, excludeCenter;
    const uint32_t kinds;  // those to list
    const bool typed;      // for a loop over objs or mobs, which passes over what the centre is inside of
    const SightSlots& sl = sightSlots(in);
    Unseen unseen{};
    const Atom* self = nullptr;  // listed however invisible
    bool overhangs = false;      // something was listed that stands on another turf
    std::vector<Atom*> areas{};  // those listed

    void add(Atom* a) {
        if (kinds & kindOf(a->tag())) out.append(Value::of(a));
    }

    // What an atom holds, objs before mobs, and last what stands elsewhere and reaches over this turf; but for
    // `excluded` and what is too invisible. `dark`: only what glows further than that in infrared, or all of the kinds
    // in `sight` if anything does.
    void held(Atom* holder, const Atom* excluded, int dark = -1, int sight = 0, bool clear = true) {
        List* c = in.contentsOf(holder, false);
        if (!c) return;
        bool glows = false;
        if (dark >= 0 && sight)
            for (const Value& v : *c)
                if (Atom* m = in.atomOf(v)) glows = glows || intAt(m, sl.infra) > dark;
        bool later[3] = {true, false, false};
        for (int pass = 0; pass < 3; ++pass) {
            if (!later[pass]) continue;
            for (const Value& v : *c) {
                const bool mob = v.tag() == Tag::Mob;
                if (!(mob || v.tag() == Tag::Obj) || !(kinds & (mob ? kMobs : kObjs))) continue;
                Atom* m = static_cast<Atom*>(v.datum());
                if (const int at = m->loc != holder ? 2 : mob ? 1 : 0; at != pass) {
                    later[at] = true;
                    continue;
                }
                if (m == excluded) continue;
                if (dark >= 0 && !(clear && intAt(m, sl.infra) > dark) &&
                    !(glows && (sight & (mob ? kSeeMobs : kSeeObjs))))
                    continue;
                if (m != self && intAt(m, sl.invisibility) > (mob ? unseen.mob : unseen.obj)) continue;
                if ((pass == 2 || overhangs) && in.reachesOver(m) && out.indexOf(v) >= 0) continue;
                overhangs = overhangs || pass == 2;
                out.append(v);
            }
        }
    }

    // The turf's area if it is to be listed: at the first of its turfs that is not too invisible to be listed itself.
    Atom* newArea(const Atom* turf) {
        Atom* a = turf->loc;
        if (!(kinds & kAreas) || !a || a->tag() != Tag::Area) return nullptr;
        if (std::find(areas.begin(), areas.end(), a) != areas.end()) return nullptr;
        if (intAt(turf, sl.invisibility) > unseen.turf) return nullptr;
        areas.push_back(a);
        return a;
    }

    void turf(Atom* t) {
        if (excludeCenter && t == o.center) return;
        if ((kinds & kTurfs) && intAt(t, sl.invisibility) <= unseen.turf) out.append(Value::of(t));
        if (Atom* a = newArea(t)) out.append(Value::of(a));
        held(t, excludeCenter ? o.center : nullptr);
    }

    bool holdsAny(Atom* holder) const {
        if (const List* c = in.contentsOf(holder, false))
            for (const Value& v : *c)
                if (kinds & kindOf(v.tag())) return true;
        return false;
    }

    void gather() {
        if (!o.center) return;
        if (o.center->tag() == Tag::Area) {  // all that is in it, whatever the size
            add(o.center);
            const Value there = in.contentsView(o.center);
            for (const Value& v : *there.list())
                if (kinds & kindOf(v.tag())) out.append(v);
            return;
        }
        const bool eyes = los && o.center->tag() == Tag::Mob;
        const int sight = eyes ? intAt(o.center, sl.sight) : 0;
        if (eyes) unseen = Unseen(intAt(o.center, sl.seeInvisible), sight);
        const bool movable = o.center->tag() == Tag::Obj || o.center->tag() == Tag::Mob;
        Atom* loc = o.center->loc;
        const bool inside = movable && loc && loc->tag() != Tag::Turf;
        if (sight & kBlind) {
            if (inside && !typed) add(loc);
            if (!excludeCenter && (!loc || (inside && (sight & kSeeSelf)))) add(o.center);
            return;
        }
        // view() and range() of a movable lead with what the centre holds, ahead of its tile; oview() and orange()
        // leave the centre and what it holds out. What other atoms hold is not listed.
        if (!excludeCenter && movable) held(o.center, nullptr);
        if (sight & kSeeSelf) self = o.center;
        // Inside a movable, that and what it holds is all there is, whatever the size; nowhere at all, only the centre.
        if (inside) {
            if (!typed) add(loc);
            return held(loc, excludeCenter ? o.center : nullptr);
        }
        if (movable && !loc) {
            if (!excludeCenter) add(o.center);
            return;
        }
        if (!o.ok || (los && o.apart())) return;
        const bool all = (sight & kSeeAll) == kSeeAll;  // neither walls nor the dark hide anything
        const SightGrid* grid = nullptr;
        auto sees = [&](int dx, int dy) {
            if (!grid) grid = &sightMap(in, o, true, eyes ? intAt(o.center, sl.seeInDark) : 0, sight & kSeeThru);
            return grid->sees(o, dx, dy);
        };
        // Seeing in infrared shows what glows on tiles that are too dark.
        const SightGrid* clear = los && !all && eyes && intAt(o.center, sl.seeInfrared)
                                     ? &sightMap(in, o, false, 0, sight & kSeeThru)
                                     : nullptr;
        const bool ground = kinds & (kTurfs | kAreas);
        const int maxR = std::max(o.dist, o.distY);
        for (int r = 0; r <= maxR; ++r)
            for (int dx = -std::min(r, o.loX); dx <= std::min(r, o.hiX); ++dx)
                for (int dy = -r; dy <= r; dy += std::abs(dx) == r ? 1 : 2 * r) {
                    if (!o.reaches(dx, dy)) continue;
                    Atom* t = in.turfAt(o.cx + dx, o.cy + dy, o.cz);
                    if (!t || (!ground && !holdsAny(t))) continue;
                    if (!los || all || sees(dx, dy)) {
                        turf(t);
                    } else if (clear && !(t->loc && intAt(t->loc, sl.luminosity) > 0)) {
                        const uint32_t from = out.size();
                        held(t, excludeCenter ? o.center : nullptr, r, sight, clear->sees(o, dx, dy));
                        if (!(sight & kSeeTurfs) || !ground || out.size() == from) continue;
                        out.insert(from, Value::of(t));
                        if (Atom* a = newArea(t)) out.insert(from + 1, Value::of(a));
                    }
                }
    }
};

Value ringList(Interp& in, const ViewOpts& o, bool los, bool excludeCenter) {
    Value res = in.heap.newList();
    Rings<List>{in, *res.list(), o, los, excludeCenter, kAtoms, false}.gather();
    return res;
}

// viewers() and hearers(): the mobs on the tiles in line of sight of the centre, for viewers() those that see it. The
// sight flag for the centre's kind sees it through walls, in the dark and however invisible, and also from inside it;
// SEE_SELF is that for the mob itself. A centre inside something has no others.
Value gatherMobs(Interp& in, const ViewOpts& o, bool excludeCenter, bool viewers) {
    Value res = in.heap.newList();
    if (!o.center) return res;
    List* out = res.list();
    const SightSlots& sl = sightSlots(in);
    const bool centerTurf = o.center->tag() == Tag::Turf;
    const int flag = centerTurf ? kSeeTurfs : o.center->tag() == Tag::Mob ? kSeeMobs : kSeeObjs;
    auto flagged = [&](const Atom* m) {
        const int sight = intAt(m, sl.sight);
        return (m == o.center && (sight & kSeeSelf)) || (!(sight & kBlind) && (sight & flag));
    };
    const bool onTile = !centerTurf && o.center->loc && o.center->loc->tag() == Tag::Turf;
    // Those inside the centre, or inside what it is in, see it by the flag alone.
    auto within = [&](Atom* holder) {
        if (List* c = in.contentsOf(holder, false))
            for (const Value& v : *c)
                if (Atom* m = in.atomOf(v);
                    m && m->tag() == Tag::Mob && flagged(m) && !(excludeCenter && m == o.center))
                    out->append(v);
    };
    if (viewers && !excludeCenter && o.center->tag() == Tag::Obj) within(o.center);
    if (!o.ok || !(centerTurf || onTile)) {
        const Atom* holder = centerTurf ? nullptr : o.center->loc;
        if (viewers && holder && holder->tag() != Tag::Area && holder->tag() != Tag::Turf) within(o.center->loc);
        return res;
    }
    const int invisibility = viewers ? intAt(o.center, sl.invisibility) : 0;
    int lit = -1;  // not worked out yet
    auto centerLit = [&] {
        if (lit < 0) lit = sightMap(in, o, true).sees(o, 0, 0);
        return lit > 0;
    };
    const int glow = centerTurf ? 0 : intAt(o.center, sl.infra);
    auto glowFor = [&](const Atom* m) { return glow && intAt(m, sl.seeInfrared) ? glow : 0; };
    const SightGrid& grid = sightMap(in, o, false);
    for (int dx = -o.loX; dx <= o.hiX; ++dx)
        for (int dy = -o.loY; dy <= o.hiY; ++dy) {
            const bool clear = grid.sees(o, dx, dy);
            if (!clear && !viewers) continue;
            Atom* t = in.turfAt(o.cx + dx, o.cy + dy, o.cz);
            List* c = t ? in.contentsOf(t, false) : nullptr;
            if (!c || (excludeCenter && t == o.center)) continue;
            for (const Value& v : *c) {
                if (v.tag() != Tag::Mob) continue;
                Atom* m = in.atomOf(v);
                if (!m || m->loc != t || (excludeCenter && m == o.center)) continue;
                if (viewers && !flagged(m) &&
                    (!clear || (intAt(m, sl.sight) & kBlind) || invisibility > intAt(m, sl.seeInvisible) ||
                     !(std::max(std::abs(dx), std::abs(dy)) < std::max(intAt(m, sl.seeInDark), glowFor(m)) ||
                       centerLit())))
                    continue;
                out->append(v);
            }
        }
    return res;
}

// ---- locate ------------------------------------------------------------------------------------

Atom* locateType(Interp& in, int type) {
    const TypeInfo& ti = *in.prog.types[static_cast<size_t>(type)];
    ObjType* target = ti.ot.get();
    switch (ti.atomKind) {
        case 1:
            for (size_t i = 0; i < in.gridSize(); ++i)
                if (Atom* t = in.gridAt(i); t && t->type()->isSubtypeOf(target)) return t;
            return nullptr;
        case 2:
        case 3:
        case 4: {
            Tag tag = ti.atomKind == 2 ? Tag::Area : ti.atomKind == 3 ? Tag::Obj : Tag::Mob;
            IdTable& tab = in.heap.table(tag);
            for (uint32_t id = 0, end = tab.bound(); id < end; ++id) {
                auto* a = static_cast<Atom*>(tab.get(id));
                if (a && !a->deleted() && a->type()->isSubtypeOf(target)) return a;
            }
            if (ti.atomKind == 2) return in.vivifyArea(type);
            return nullptr;
        }
        default: return nullptr;
    }
}

// The object a "[0x...]" / \ref text names: any heap kind but a string (a datum, an atom, an image, a list).
Value byRefText(Interp& in, std::string_view s) {
    const bool bracketed = !s.empty() && s.front() == '[';
    while (!s.empty() && (s.front() == ' ' || s.front() == '[')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == ']')) s.remove_suffix(1);
    if (s.size() < 3 || s[0] != '0' || (s[1] != 'x' && s[1] != 'X')) return Value();
    char* end = nullptr;
    std::string tmp(s.substr(2));
    unsigned long long v = std::strtoull(tmp.c_str(), &end, 16);
    if (!end || *end) return Value();
    Tag t = static_cast<Tag>((v >> 24) & 0x7f);
    const bool look = uint8_t(t) == Interp::kAppearanceRef;
    if (look) t = Tag::Image;
    const uint8_t own = uint8_t(t) == 0x53 || uint8_t(t) == 0x56 || uint8_t(t) == 0x57 ? uint8_t(t) : 0;
    if (own) t = Tag::Datum;
    const uint32_t id = uint32_t(v & 0xffffff);
    if (bracketed) {  // what has no object of its own
        if (t == Tag(0x26)) return in.prog.procAt(id) ? Value::immediate(t, id) : Value();
        if (t == Tag(0x29)) return id < in.prog.dmb.map.protos.size() ? Value::immediate(t, id) : Value();
        if (t == Tag::World) return id == 0 ? Value::immediate(Tag::World, 0) : Value();
        if (t == Tag::DatumType || t == Tag::TurfType || t == Tag::AreaType || t == Tag::ObjType || t == Tag::MobType) {
            const Value type = Value::immediate(Tag::DatumType, id);
            return id < in.prog.types.size() && in.refWordOf(type) == uint32_t(v) ? type : Value();
        }
        if (uint8_t(t) == Program::kResourceTag) {
            const uint32_t n = uint32_t(in.prog.dmb.resourceRefs.size());
            const Value file = Value::immediate(t, id < n ? id : id - n + Program::kIconCacheBase);
            return id < n || in.prog.madeIcon(file) ? file : Value();
        }
    }
    if (t == Tag::World) return Value();
    HeapObject* o = in.heap.byId(t, id);
    if (!o || (t == Tag::String && !bracketed)) return Value();
    if (t == Tag::String) return Value::of(o);
    if (t != Tag::List && static_cast<Datum*>(o)->deleted()) return Value();
    Value found = Value::of(o);
    if (t != Tag::List && in.typeOf(found) == in.prog.ptrType) return Value();
    if (in.ownRefKind(found) != own) return Value();
    return found;
}

Value locateValue(Interp& in, const Value& v) {
    if (v.isHeap() && !v.isString()) return v;
    if (v.isString()) {
        std::string_view s = v.str()->view();
        if (Value r = byRefText(in, s); !r.isNull()) return r;
        // "[tag]" (a common REF() macro's form for a tagged datum) names the tag; it never names a "[0x..." ref or the
        // literal text "[tag]".
        if (s.size() >= 2 && s.front() == '[' && s.back() == ']') {
            std::string_view inner = s;
            while (inner.size() >= 2 && inner.front() == '[' && inner.back() == ']')
                inner = inner.substr(1, inner.size() - 2);
            if (inner.size() >= 2 && inner[0] == '0' && (inner[1] == 'x' || inner[1] == 'X')) return Value();
            const DmString* ts = in.heap.strings().find(inner);
            if (ts)
                if (Value t = in.locateTag(ts); !t.isNull()) return t;
            return Value();
        }
        if (Value t = in.locateTag(v.str()); !t.isNull()) return t;
        int t = in.prog.typeByPath(s);
        if (t >= 0) {
            Atom* a = locateType(in, t);
            return a ? Value::of(a) : Value();
        }
        return Value();
    }
    if (v.tag() == Tag::DatumType) {
        Atom* a = locateType(in, int(v.immediateId()));
        return a ? Value::of(a) : Value();
    }
    return Value();
}

Status opLocate3(Interp& in, Frame& f, const Ins&) {
    Value z = f.pop(), y = f.pop(), x = f.pop();
    Atom* t =
        x.isNumber() && y.isNumber() && z.isNumber() ? in.turfAt(int(x.num()), int(y.num()), int(z.num())) : nullptr;
    f.push(t ? Value::of(t) : Value());
    return Status::Ok;
}

Status opLocate(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    f.push(locateValue(in, v));
    return Status::Ok;
}

Status opLocateIn(Interp& in, Frame& f, const Ins&) {
    Value container = f.pop();
    Value type = f.pop();
    std::vector<Value> items;
    if (container.tag() == Tag::World) {
        Value l = in.worldVar(in.prog.nm.contents);
        items.assign(l.list()->begin(), l.list()->end());
    } else if (container.isList()) {
        items.assign(container.list()->begin(), container.list()->end());
    } else if (Atom* a = in.atomOf(container)) {
        if (a->tag() == Tag::Area) {  // an area holds its turfs and what stands on them
            Value view = in.contentsView(a);
            items.assign(view.list()->begin(), view.list()->end());
        } else if (List* c = in.contentsOf(a, false)) {
            items.assign(c->begin(), c->end());
        }
    }
    Value res;
    if (type.isString() && type.str()->view().substr(0, 1) != "/") {
        Value want = byRefText(in, type.str()->view());
        Value tagged = !want.isNull() ? Value() : in.locateTag(type.str());
        for (const Value& it : items)
            if ((!want.isNull() && it.bits() == want.bits()) || (!tagged.isNull() && it.bits() == tagged.bits())) {
                res = it;
                break;
            }
    } else {
        int t = type.tag() == Tag::DatumType ? int(type.immediateId())
                : type.isString()            ? in.prog.typeByPath(type.str()->view())
                                             : -1;
        if (t >= 0)
            for (const Value& it : items) {
                int it_t = in.typeOf(it);
                if (it_t >= 0 && !it.isString() &&
                    in.prog.types[size_t(it_t)]->ot->isSubtypeOf(in.prog.types[size_t(t)]->ot.get())) {
                    res = it;
                    break;
                }
            }
    }
    f.condFlag = truthy(res);
    f.push(std::move(res));
    return Status::Ok;
}

// ---- range / view ------------------------------------------------------------------------------

template <bool Los, bool ExcludeCenter>
Status opViewLike(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    ViewOpts o = resolveView(in, f, a, b);
    if (o.badSize) return in.raise(f, "invalid view size");
    if (o.client) lookFromEye(in, o, a, b);
    f.push(ringList(in, o, Los, ExcludeCenter || o.client));
    return Status::Ok;
}

template <bool ExcludeCenter, bool Viewers>
Status opViewers(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    ViewOpts o = resolveView(in, f, a, b);
    if (o.badSize) return in.raise(f, "invalid view size");
    f.push(gatherMobs(in, o, ExcludeCenter && !o.client, Viewers));
    return Status::Ok;
}

Status opNop(Interp&, Frame&, const Ins&) { return Status::Ok; }

// ---- block -------------------------------------------------------------------------------------

Value blockTurfs(Interp& in, int x1, int y1, int z1, int x2, int y2, int z2) {
    Value res = in.heap.newList();
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    if (z1 > z2) std::swap(z1, z2);
    x1 = std::max(x1, 1);
    y1 = std::max(y1, 1);
    z1 = std::max(z1, 1);
    x2 = std::min(x2, in.maxX());
    y2 = std::min(y2, in.maxY());
    z2 = std::min(z2, in.maxZ());
    for (int z = z1; z <= z2; ++z)
        for (int y = y1; y <= y2; ++y)
            for (int x = x1; x <= x2; ++x)
                if (Atom* t = in.turfAt(x, y, z)) res.list()->append(Value::of(t));
    return res;
}

Status opBlock2(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    int ax, ay, az, bx, by, bz;
    if (a.tag() != Tag::Turf || b.tag() != Tag::Turf || !xyzOf(in, a, ax, ay, az) || !xyzOf(in, b, bx, by, bz)) {
        f.push(in.heap.newList());
        return Status::Ok;
    }
    f.push(blockTurfs(in, ax, ay, az, bx, by, bz));
    return Status::Ok;
}

Status opBlock6(Interp& in, Frame& f, const Ins&) {
    Value v[6];
    for (int i = 5; i >= 0; --i) v[i] = f.pop();
    for (int i = 3; i < 6; ++i)  // a corner left out is the first one's
        if (v[i].isNull()) v[i] = v[i - 3];
    f.push(blockTurfs(in, int(numOf(v[0])), int(numOf(v[1])), int(numOf(v[2])), int(numOf(v[3])), int(numOf(v[4])),
                      int(numOf(v[5]))));
    return Status::Ok;
}

// ---- get_* -------------------------------------------------------------------------------------

Status opGetStep(Interp& in, Frame& f, const Ins&) {
    Value dir = f.pop(), ref = f.pop();
    int x, y, z;
    Atom* t = nullptr;
    if (xyzOf(in, ref, x, y, z)) {
        int dx, dy;
        const int d = int(numOf(dir));
        dirDelta(d, dx, dy);
        t = in.turfAt(x + dx, y + dy, z + ((d & UP) ? 1 : (d & DOWN) ? -1 : 0));
    }
    f.push(t ? Value::of(t) : Value());
    return Status::Ok;
}

Status opGetStepTowards(Interp& in, Frame& f, const Ins&) {
    Value trg = f.pop(), ref = f.pop();
    int ax, ay, az, bx, by, bz;
    Atom* t = nullptr;
    if (xyzOf(in, ref, ax, ay, az) && xyzOf(in, trg, bx, by, bz)) {
        int dx, dy;
        dirDelta(dirBetween(ax, ay, bx, by), dx, dy);
        t = in.turfAt(ax + dx, ay + dy, az);
    }
    f.push(t ? Value::of(t) : Value());
    return Status::Ok;
}

Status opGetDist(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    if (a.bits() == b.bits() && !a.isNull()) {
        f.push(Value::number(-1));
        return Status::Ok;
    }
    int ax, ay, az, bx, by, bz;
    if (!xyzOf(in, a, ax, ay, az) || !xyzOf(in, b, bx, by, bz)) {
        f.push(Value::number(INFINITY));
        return Status::Ok;
    }
    f.push(Value::number(float(std::max(std::abs(bx - ax), std::abs(by - ay)))));
    return Status::Ok;
}

Status opGetDir(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    int ax, ay, az, bx, by, bz;
    if (!xyzOf(in, a, ax, ay, az) || !xyzOf(in, b, bx, by, bz)) {
        f.push(Value::number(0));
        return Status::Ok;
    }
    f.push(Value::number(float(dirBetween(ax, ay, bx, by))));
    return Status::Ok;
}

template <Tag T1, Tag T2>
Status opIsKind(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    Atom* a = in.atomOf(v);
    f.condFlag = a && (a->tag() == T1 || a->tag() == T2);
    return Status::Ok;
}

Status opIsLoc(Interp& in, Frame& f, const Ins&) {
    f.condFlag = in.atomOf(f.pop()) != nullptr;
    return Status::Ok;
}

// ---- bounds ----------------------------------------------------------------------------------------

bool boxOf(Interp& in, const Value& v, double& left, double& bottom, double& w, double& h, int& z) {
    Atom* a = in.atomOf(v);
    int x, y;
    if (!a || !(a->tag() == Tag::Turf || (a->loc && a->loc->tag() == Tag::Turf)) || !xyzOf(in, v, x, y, z))
        return false;
    double size = in.iconSize();
    auto var = [&](const char* nm, double def) {
        uint16_t s = a->type()->slotOf(in.heap.strings().find(nm));
        if (s == ObjType::kNoSlot) return def;
        const Value& q = a->get(s);
        return q.isNumber() ? double(q.num()) : def;
    };
    left = (x - 1) * size + var("step_x", 0) + var("bound_x", 0);
    bottom = (y - 1) * size + var("step_y", 0) + var("bound_y", 0);
    w = var("bound_width", size);
    h = var("bound_height", size);
    return true;
}

// bounds() and obounds(): what a rectangle touches, each turf followed by the movables on it. The rectangle is that of
// Ref (src unless given) grown by Dist; or moved by x,y and made w,h larger; x,y,w,h,z in pixels from the map's corner;
// around one pixloc or between two; or that of Ref moved by one vector and made larger by a second.
template <bool Exclude>
Status opBounds(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    std::vector<Value> args(n);
    for (uint32_t k = n; k-- > 0;) args[k] = f.pop();
    double l = 0, b = 0, w = 0, h = 0;
    int z = 0;
    auto num = [&](size_t q) { return q < args.size() ? double(numOf(args[q])) : 0.0; };
    const Atom* self = nullptr;
    const bool point = !args.empty() && isPixloc(in, args[0]);
    float p[3] = {}, q[3] = {};
    if (point) pixlocXYZ(in, args[0], p);
    if (point && args.size() > 1 && isPixloc(in, args[1])) {
        pixlocXYZ(in, args[1], q);
        if (p[2] != q[2]) return in.raise(f, "invalid bounds");
        l = std::min(p[0], q[0]) - 1, b = std::min(p[1], q[1]) - 1;
        w = std::max(p[0], q[0]) - 1 - l, h = std::max(p[1], q[1]) - 1 - b;
        z = int(p[2]);
    } else if (args.size() >= 4 && args[0].isNumber()) {
        l = num(0) - 1, b = num(1) - 1, w = num(2), h = num(3);
        if (Atom* s = in.atomOf(f.src); args.size() < 5 && s) {
            int x, y;
            in.coordsOf(s, x, y, z);
        } else {
            z = args.size() > 4 ? int(num(4)) : 1;
        }
        if (!z && args.size() < 5) z = 1;
        if (z < 1 || z > in.maxZ()) return in.raise(f, "invalid bounds");
    } else {
        size_t at = 1;
        Value ref = args.empty() ? f.src : args[0];
        if (ref.isNumber()) ref = f.src, at = 0;
        self = in.atomOf(ref);
        if (point && !Exclude)
            l = p[0] - 1, b = p[1] - 1, z = int(p[2]);
        else if (!self || !boxOf(in, ref, l, b, w, h, z))
            return in.raise(f, "invalid bounds");
        if (at < args.size() && isVector(in, args[at])) {
            auto part = [&](size_t k, int64_t c) {
                Value v;
                return k < args.size() && isVector(in, args[k]) && vectorAt(in, args[k], c, v) ? double(numOf(v)) : 0.0;
            };
            l += part(at, 1), b += part(at, 2);
            w += part(at + 1, 1), h += part(at + 1, 2);
        } else if (args.size() > at + 1) {
            l += num(at), b += num(at + 1);
            w += num(at + 2), h += num(at + 3);
        } else {
            const double d = num(at);
            l -= d, b -= d, w += 2 * d, h += 2 * d;
        }
    }
    Value out = in.heap.newList();
    const double size = in.iconSize();
    {
        const int x0 = std::max(0, int(std::floor(l / size))), y0 = std::max(0, int(std::floor(b / size)));
        const int x1 = std::min(in.maxX(), int(std::ceil(std::min((l + w) / size, 1e6))));
        const int y1 = std::min(in.maxY(), int(std::ceil(std::min((b + h) / size, 1e6))));
        for (int ty = y0; ty < y1; ++ty)
            for (int tx = x0; tx < x1; ++tx) {
                Atom* t = in.turfAt(tx + 1, ty + 1, z);
                if (!t) continue;
                if (!(Exclude && t == self)) out.list()->append(Value::of(t));
                if (List* c = in.contentsOf(t, false))
                    for (const Value& v : *c) {
                        Atom* a = in.atomOf(v);
                        if (!a || (Exclude && a == self) || !in.prog.types[a->vmFlags]->movable) continue;
                        double al, ab, aw, ah;
                        int az;
                        if (!in.fillsTile(a) && (!boxOf(in, v, al, ab, aw, ah, az) || al >= l + w || l >= al + aw ||
                                                 ab >= b + h || b >= ab + ah))
                            continue;
                        if (in.reachesOver(a) && out.list()->indexOf(v) >= 0) continue;
                        out.list()->append(v);
                    }
            }
    }
    f.push(std::move(out));
    return Status::Ok;
}

Status opBoundsDist(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    double al, ab, aw, ah, bl, bb, bw, bh;
    int az, bz;
    if (!boxOf(in, a, al, ab, aw, ah, az) || !boxOf(in, b, bl, bb, bw, bh, bz) || az != bz) {
        f.push(Value::number(HUGE_VALF));
        return Status::Ok;
    }
    double dx = std::max(al - (bl + bw), bl - (al + aw)), dy = std::max(ab - (bb + bh), bb - (ab + ah));
    f.push(Value::number(static_cast<float>(std::max(dx, dy))));
    return Status::Ok;
}

}  // namespace

// atom.locs: [the container] for an atom inside another atom, else the turfs its bounding box covers.
Value Interp::locsOf(Atom* a) {
    Value l = heap.newList();
    if (a->tag() != Tag::Turf && a->loc && a->loc->tag() != Tag::Turf) {
        l.list()->append(Value::of(a->loc));
        return l;
    }
    Atom* t = turfOf(*this, a);
    if (!t) return l;
    auto dim = [&](const char* nm, float def) {
        uint16_t s = a->type()->slotOf(heap.strings().find(nm));
        return s == ObjType::kNoSlot ? def : numOf(a->get(s));
    };
    int sz = std::max(1, iconSize());
    int bx = int(dim("bound_x", 0)) + int(dim("step_x", 0)), by = int(dim("bound_y", 0)) + int(dim("step_y", 0));
    int rx = bx + int(dim("bound_width", 32)), ry = by + int(dim("bound_height", 32));
    auto fl = [&](int v) { return int(std::floor(double(v) / sz)); };
    auto ce = [&](int v) { return int(std::ceil(double(v) / sz)); };
    int x, y, z;
    coordsOf(t, x, y, z);
    for (int cy = fl(by); cy < std::max(ce(ry), fl(by) + 1); ++cy)
        for (int cx = fl(bx); cx < std::max(ce(rx), fl(bx) + 1); ++cx)
            if (Atom* c = turfAt(x + cx, y + cy, z)) l.list()->append(Value::of(c));
    return l;
}

Status viewLoop(Interp& in, Frame& f, int kind, const Value& a, const Value& b, uint32_t mask, bool typed,
                std::vector<Value>& items) {
    ViewOpts o = resolveView(in, f, a, b);
    if (o.badSize) return in.raise(f, "invalid view size");
    const uint32_t kinds = mask ? mask & kAtoms : kAtoms;
    if (!kinds) return Status::Ok;
    const bool other = (kind & 1) && !(kind >= 4 && o.client);
    if (kind >= 4) {
        const Value mobs = gatherMobs(in, o, other, kind < 6);
        if (kinds & kMobs) items.assign(mobs.list()->begin(), mobs.list()->end());
        return Status::Ok;
    }
    if (o.client) lookFromEye(in, o, a, b);
    LoopItems out{items};
    // Whether a turf seen by what glows on it is listed depends on things of every kind.
    const bool whole = kind < 2 && o.center && o.center->tag() == Tag::Mob && (kinds & (kTurfs | kAreas)) &&
                       intAt(o.center, sightSlots(in).seeInfrared);
    Rings<LoopItems>{in, out, o, kind < 2, other || o.client, whole ? kAtoms : kinds, typed}.gather();
    if (whole) std::erase_if(items, [&](const Value& v) { return !(kinds & kindOf(v.tag())); });
    return Status::Ok;
}

Value blockList(Interp& in, const Value* v, int n) {
    if (n == 2) {
        int ax, ay, az, bx, by, bz;
        if (!xyzOf(in, v[0], ax, ay, az) || !xyzOf(in, v[1], bx, by, bz)) return in.heap.newList();
        return blockTurfs(in, ax, ay, az, bx, by, bz);
    }
    return blockTurfs(in, int(numOf(v[0])), int(numOf(v[1])), int(numOf(v[2])), int(numOf(v[3])), int(numOf(v[4])),
                      int(numOf(v[5])));
}

Atom* Interp::vivifyArea(int type) {
    Value av = instantiate(type);
    auto* a = static_cast<Atom*>(av.datum());
    av.releaseBits();
    areas_.push_back(a);
    const DmString* nn = heap.strings().find("New");
    if (ProcInfo* p = nn ? prog.findProc(type, nn) : nullptr) callFromNative(p, Value::of(a), {});
    return a;
}

void registerAtomOps() {
    reg(0x5a, opLocate3, "LOCATE3");
    reg(0x5b, opLocate, "LOCATE");
    reg(0x97, opLocateIn, "LOCATEIN");
    reg(0x59, opViewLike<false, false>, "RANGE");
    reg(0xad, opViewLike<false, true>, "ORANGE");
    reg(0xae, opNop, "RANGETRAIL");
    reg(0x1b, opViewLike<true, false>, "VIEW1B");
    reg(0x1c, opViewLike<true, true>, "OVIEW1C");
    reg(0x1d, opViewLike<true, false>, "VIEW");
    reg(0x1e, opViewLike<true, true>, "OVIEW");
    reg(0xe5, opViewers<false, true>, "VIEWERS");
    reg(0xe6, opViewers<true, true>, "OVIEWERS");
    reg(0xe7, opViewers<false, false>, "HEARERS");
    reg(0xe8, opViewers<true, false>, "OHEARERS");
    reg(0x1f, opBlock2, "BLOCK2");
    reg(0x170, opBlock6, "BLOCK6");
    reg(0x90, opGetStep, "GET_STEP");
    reg(0x93, opGetStepTowards, "GET_STEP_TOWARDS");
    reg(0x95, opGetDist, "GET_DIST");
    reg(0x96, opGetDir, "GET_DIR");
    reg(0x11b, opBounds<false>, "BOUNDS");
    reg(0x11c, opBounds<true>, "OBOUNDS");
    reg(0x11d, opBoundsDist, "BOUNDS_DIST");
    reg(0x13, opIsLoc, "ISLOC");
    reg(0x14, opIsKind<Tag::Mob, Tag::Mob>, "ISMOB");
    reg(0x15, opIsKind<Tag::Obj, Tag::Obj>, "ISOBJ");
    reg(0x16, opIsKind<Tag::Area, Tag::Area>, "ISAREA");
    reg(0x17, opIsKind<Tag::Turf, Tag::Turf>, "ISTURF");
}

bool Interp::tileInSight(Atom* from, int dist, int dx, int dy) {
    ViewOpts o;
    Atom* t = turfOf(*this, from);
    if (!t || std::abs(dx) > dist || std::abs(dy) > dist) return false;
    coordsOf(t, o.cx, o.cy, o.cz);
    o.loX = o.hiX = o.loY = o.hiY = o.dist = o.distY = dist;
    o.center = from;
    o.ok = true;
    return sightMap(*this, o, false).sees(o, dx, dy);
}

}  // namespace within::vm
