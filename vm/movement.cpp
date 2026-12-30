// Move(): what is asked, in which order, what is bumped and how far a movable gets. Positions are pixels from the map's
// corner. world.movement_mode decides who asks the things on a turf: in LEGACY the base turf/Enter and turf/Exit do,
// for those that fill just their tile, and one thing is bumped for a turf that refuses; in TILE and PIXEL the move
// itself asks each thing the mover's box comes to touch, and bumps every one that refuses.
#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "ops.h"

namespace within::vm {

namespace {

constexpr int kLegacy = 0, kTile = 1;
constexpr int kTileMover = 2048;  // appearance_flags

bool flag(const Atom* a, const DmString* name) {
    const uint16_t s = a->type()->slotOf(name);
    return s != ObjType::kNoSlot && truthy(a->peek(s));
}

double numAt(const Atom* a, uint16_t slot) { return slot == ObjType::kNoSlot ? 0.0 : double(numOf(a->peek(slot))); }

struct Box {
    double l = 0, b = 0, r = 0, t = 0;
    bool touches(const Box& o) const { return l < o.r && o.l < r && b < o.t && o.b < t; }
};

// The direction of a displacement: a diagonal within 22.5 degrees of one, 0 for none.
int heading(double dx, double dy) {
    const double ax = std::fabs(dx), ay = std::fabs(dy);
    const double flat = 0.41421356237;
    int d = 0;
    if (ax > 0 && ax >= ay * flat) d |= dx > 0 ? 4 : 8;
    if (ay > 0 && ay >= ax * flat) d |= dy > 0 ? 1 : 2;
    return d;
}

bool idLess(const Value& p, const Value& q) { return p.datum()->idKind < q.datum()->idKind; }

bool holds(const std::vector<Value>& l, const Value& v) {
    return std::any_of(l.begin(), l.end(), [&](const Value& e) { return e.bits() == v.bits(); });
}

}  // namespace

int Interp::moveMode() const { return int(prog.dmb.movementDescriptor >> 2 & 3); }

const Interp::BoxSlots& Interp::boxSlots() {
    if (boxSlots_.stepX == ObjType::kNoSlot)
        if (const int t = prog.typeByPath("/atom/movable"); t >= 0) {
            const ObjType& ot = *prog.types[size_t(t)]->ot;
            auto slot = [&](const char* n) { return ot.slotOf(heap.strings().find(n)); };
            boxSlots_ = {slot("step_x"),      slot("step_y"),       slot("bound_x"),   slot("bound_y"),
                         slot("bound_width"), slot("bound_height"), slot("step_size"), slot("appearance_flags")};
        }
    return boxSlots_;
}

bool Interp::isBoxSlot(uint16_t slot) {
    const BoxSlots& s = boxSlots();
    return slot == s.stepX || slot == s.stepY || slot == s.boundX || slot == s.boundY || slot == s.width ||
           slot == s.height || (slot != ObjType::kNoSlot && (slot == s.stepSize || slot == s.flags));
}

bool Interp::fillsTile(const Atom* a) {
    const BoxSlots& s = boxSlots();
    const double sz = iconSize();
    return numAt(a, s.stepX) == 0 && numAt(a, s.stepY) == 0 && numAt(a, s.boundX) == 0 && numAt(a, s.boundY) == 0 &&
           numAt(a, s.width) == sz && numAt(a, s.height) == sz;
}

// A size of whole tiles, or an offset of whole tiles.
bool Interp::wholeTiles(uint16_t slot, double v) {
    const BoxSlots& s = boxSlots();
    const bool size = slot == s.width || slot == s.height || slot == s.stepSize;
    return std::fmod(v, double(iconSize())) == 0 && (!size || v > 0);
}

// Moves whole tiles, whatever its step_size.
bool Interp::movesByTile(const Atom* a) {
    return moveMode() == kTile || (int(numAt(a, boxSlots().flags)) & kTileMover);
}

// ---- the turfs a box reaches over --------------------------------------------------------------------

namespace {

// The turfs under a box, row by row from the south; those off the map are left out.
void turfsUnder(Interp& in, const Box& b, int z, std::vector<Value>& out) {
    const double sz = in.iconSize();
    const int x0 = int(std::floor(b.l / sz)), y0 = int(std::floor(b.b / sz));
    const int x1 = std::min(std::max(int(std::ceil(b.r / sz)) - 1, x0), in.maxX() - 1);
    const int y1 = std::min(std::max(int(std::ceil(b.t / sz)) - 1, y0), in.maxY() - 1);
    for (int y = std::max(y0, 0); y <= y1; ++y)
        for (int x = std::max(x0, 0); x <= x1; ++x)
            if (Atom* t = in.turfAt(x + 1, y + 1, z)) out.push_back(Value::of(t));
}

Box boxAt(Interp& in, const Atom* a, double x, double y) {
    const Interp::BoxSlots& s = in.boxSlots();
    const double l = x + numAt(a, s.boundX), b = y + numAt(a, s.boundY);
    return {l, b, l + numAt(a, s.width), b + numAt(a, s.height)};
}

// The box of what stands on a turf.
Box boxOf(Interp& in, const Atom* a) {
    const double sz = in.iconSize();
    int x, y, z;
    in.coordsOf(a->tag() == Tag::Turf ? a : a->loc, x, y, z);
    const double l = (x - 1) * sz, b = (y - 1) * sz;
    if (a->tag() == Tag::Turf) return {l, b, l + sz, b + sz};
    const Interp::BoxSlots& s = in.boxSlots();
    return boxAt(in, a, l + numAt(a, s.stepX), b + numAt(a, s.stepY));
}

}  // namespace

void Interp::dropOverhang(Atom* a) {
    auto it = overhangs_.find(a);
    if (it == overhangs_.end()) return;
    const std::vector<Atom*> turfs = std::move(it->second);
    overhangs_.erase(it);
    const Value v = Value::of(a);
    const bool was = opqInSetLoc;
    opqInSetLoc = true;
    for (Atom* t : turfs) {
        touchArea(t);
        List* c = contentsOf(t, false);
        if (const int64_t i = c ? c->lastIndexOf(v) : -1; i >= 0) c->removeAt(uint32_t(i));
    }
    opqInSetLoc = was;
}

void Interp::boxChanged(Atom* a) {
    if (movesByTile(a)) {  // whole tiles only
        const BoxSlots& b = boxSlots();
        for (const uint16_t s : {b.stepX, b.stepY, b.boundX, b.boundY, b.width, b.height, b.stepSize})
            if (s != ObjType::kNoSlot && !wholeTiles(s, numAt(a, s)))
                a->set(s, Value::number(s == b.width || s == b.height || s == b.stepSize ? float(iconSize()) : 0.0f));
    }
    std::vector<Value> under;
    if (a->loc && a->loc->tag() == Tag::Turf && a->loc->tile && !fillsTile(a)) {
        int x, y, z;
        coordsOf(a->loc, x, y, z);
        turfsUnder(*this, boxOf(*this, a), z, under);
        std::erase_if(under, [&](const Value& t) { return t.datum() == a->loc; });
    }
    auto it = overhangs_.find(a);
    if (it == overhangs_.end() && under.empty()) return;
    std::vector<Atom*> now;
    for (const Value& t : under) now.push_back(static_cast<Atom*>(t.datum()));
    const std::vector<Atom*> was = it == overhangs_.end() ? std::vector<Atom*>() : it->second;
    if (was == now) return;
    const Value v = Value::of(a);
    const bool moving = opqInSetLoc;
    opqInSetLoc = true;
    for (Atom* t : was) {
        if (std::find(now.begin(), now.end(), t) != now.end()) continue;
        touchArea(t);
        List* c = contentsOf(t, false);
        if (const int64_t i = c ? c->lastIndexOf(v) : -1; i >= 0) c->removeAt(uint32_t(i));
    }
    for (Atom* t : now) {
        if (std::find(was.begin(), was.end(), t) != was.end()) continue;
        touchArea(t);
        contentsOf(t, true)->append(v);
    }
    opqInSetLoc = moving;
    if (now.empty())
        overhangs_.erase(a);
    else
        overhangs_[a] = std::move(now);
}

// Contents: the objs, the mobs, then what only reaches over a turf.
void Interp::appendOwn(Atom* loc, const Value& v) {
    List* c = contentsOf(loc, true);
    uint32_t at = c->size();
    if (loc->tag() != Tag::Area && v.tag() != Tag::Turf)
        while (at > 0) {
            const Atom* o = atomOf(c->at(at - 1));
            if (!o || (o->loc == loc && (o->tag() != Tag::Mob || v.tag() == Tag::Mob))) break;
            --at;
        }
    if (at == c->size())
        c->append(v);
    else
        c->insert(at, v);
}

Value Interp::moveUsr() const {
    const Atom* gone = moveUsr_ ? atomOf(*moveUsr_) : nullptr;
    return moveUsr_ && !(gone && gone->deleted()) ? *moveUsr_ : Value();
}

// ---- the base procs -------------------------------------------------------------------------------------

ProcInfo* Interp::moveProc(const Atom* a, MoveProc p) {
    static const char* const names[] = {"Enter",   "Exit",    "Entered",   "Exited", "Cross",
                                        "Uncross", "Crossed", "Uncrossed", "Bump"};
    if (!moveNamesKnown_) {
        for (size_t i = 0; i < moveNames_.size(); ++i) moveNames_[i] = heap.strings().find(names[i]);
        moveNamesKnown_ = true;
    }
    const DmString* n = moveNames_[size_t(p)];
    return n ? prog.findProc(int(a->vmFlags), n) : nullptr;
}

static bool inGroupOf(Interp& in, const Atom* mover, const Atom* mob) {
    if (mover->tag() != Tag::Mob || mob->tag() != Tag::Mob) return false;
    const uint16_t s = mob->type()->slotOf(in.prog.nm.group);
    if (s == ObjType::kNoSlot || !mob->peek(s).isList()) return false;
    return mob->peek(s).list()->indexOf(Value::of(const_cast<Atom*>(mover))) >= 0;
}

bool Interp::baseCross(Atom* mover, Atom* obstacle) {
    if (!mover || !flag(mover, prog.nm.density) || !flag(obstacle, prog.nm.density)) return true;
    return moveMode() != kLegacy && inGroupOf(*this, mover, obstacle);
}

bool Interp::crossAllowed(Atom* mover, Atom* obstacle) {
    if (ProcInfo* p = moveProc(obstacle, MoveProc::Cross))
        return truthy(callFromNative(p, Value::of(obstacle), {Value::of(mover)}, moveUsr()));
    return baseCross(mover, obstacle);
}

namespace {

// What stands on a turf and fills it: the things the base Enter and Exit ask in LEGACY.
std::vector<Value> tileFillers(Interp& in, Atom* turf, const Atom* except) {
    std::vector<Value> out;
    if (List* c = in.contentsOf(turf, false))
        for (const Value& v : *c)
            if (Atom* o = in.atomOf(v);
                o && o != except && o->loc == turf && in.prog.types[o->vmFlags]->movable && in.fillsTile(o))
                out.push_back(v);
    return out;
}

}  // namespace

bool Interp::enterAllowed(Atom* loc, Atom* mover, const Value& from) {
    if (!loc) return true;
    if (!mover) {  // the plain density rule
        if (flag(loc, prog.nm.density)) return false;
        if (List* c = contentsOf(loc, false))
            for (const Value& v : *c)
                if (Atom* o = atomOf(v); o && flag(o, prog.nm.density)) return false;
        return true;
    }
    if (loc->tag() == Tag::Area) {
        ProcInfo* p = moveProc(loc, MoveProc::Cross);
        return !p || truthy(callFromNative(p, Value::of(loc), {Value::of(mover), from}, moveUsr()));
    }
    if (loc->tag() != Tag::Turf) return true;
    if (!crossAllowed(mover, loc)) return false;
    if (moveMode() == kLegacy)
        for (const Value& v : tileFillers(*this, loc, mover))
            if (!crossAllowed(mover, atomOf(v))) return false;  // the rest are not asked
    return true;
}

bool Interp::exitAllowed(Atom* loc, Atom* mover, const Value& to) {
    if (!loc || !mover) return true;
    ProcInfo* p = moveProc(loc, MoveProc::Uncross);
    if (loc->tag() == Tag::Area) {  // its answer changes nothing
        if (p) callFromNative(p, Value::of(loc), {Value::of(mover), to}, moveUsr());
        return true;
    }
    if (loc->tag() != Tag::Turf) return true;
    const Value who = Value::of(mover);
    if (p && !truthy(callFromNative(p, Value::of(loc), {who}, moveUsr()))) return false;
    if (moveMode() == kLegacy)
        for (const Value& v : tileFillers(*this, loc, mover))
            if (ProcInfo* q = moveProc(atomOf(v), MoveProc::Uncross);
                q && !truthy(callFromNative(q, v, {who}, moveUsr())))
                return false;
    return true;
}

// The base Entered and Exited of a turf and an area: they call Crossed and Uncrossed with the same two arguments.
void Interp::basePassed(Atom* loc, MoveProc what, std::vector<Value> args) {
    if (loc->tag() != Tag::Turf && loc->tag() != Tag::Area) return;
    ProcInfo* p = moveProc(loc, what == MoveProc::Entered ? MoveProc::Crossed : MoveProc::Uncrossed);
    if (!p) return;
    args.resize(2);
    callFromNative(p, Value::of(loc), std::move(args), moveUsr());
}

// The base mob/Bump: a mob in the obstacle's group changes places with it.
void Interp::baseBump(Atom* mover, Atom* obstacle) {
    if (!obstacle || !inGroupOf(*this, mover, obstacle)) return;
    const Value a = Value::of(mover), b = Value::of(obstacle);
    Atom* here = mover->loc;
    Atom* there = obstacle->loc;
    setLoc(mover, there);
    setLoc(obstacle, here);
}

// ---- one move ----------------------------------------------------------------------------------------------

namespace {

struct Refusal {
    Value who;
    Box box;
    bool boxed = true;
    double at = 0;
};

class Move {
public:
    Move(Interp& i, Atom* mover) : in(i), a(mover), self(Value::of(mover)), legacy(i.moveMode() == kLegacy) {
        const Interp::BoxSlots& s = in.boxSlots();
        sz = in.iconSize();
        Atom* from = a->loc;
        if (from && from->tag() == Tag::Turf && from->tile) {
            int tx, ty;
            in.coordsOf(from, tx, ty, z);
            x = (tx - 1) * sz + numAt(a, s.stepX);
            y = (ty - 1) * sz + numAt(a, s.stepY);
            placed = true;
        }
    }

    Interp& in;
    Atom* a;
    Value self;
    const bool legacy;
    double sz = 32, x = 0, y = 0;
    int z = 0;
    bool placed = false;   // stands on a turf, at x,y
    bool stopped = false;  // refused, or taken elsewhere on the way

    bool offMap(double px, double py) const {
        const Box b = boxAt(in, a, px, py);
        return b.l < 0 || b.b < 0 || b.r > in.maxX() * sz || b.t > in.maxY() * sz;
    }

    // From where it stands to nx,ny,nz (or into `holder`, which is no turf). A slide gets as far as what refuses it;
    // any other move all the way or nowhere. Returns the part of the way it went.
    double go(double nx, double ny, int nz, Atom* holder, bool slide) {
        Value from = a->loc ? Value::of(a->loc) : Value();
        Atom* oldLoc = a->loc;
        Atom* to = holder ? holder : turfOver(nx, ny, nz);
        if (!to) return refused();
        Value toV = Value::of(to);

        const Box was = placed ? boxAt(in, a, x, y) : Box();
        Box now = holder ? Box() : boxAt(in, a, nx, ny);
        std::vector<Value> oldTurfs, newTurfs;
        if (placed) turfsUnder(in, was, z, oldTurfs);
        if (!holder) turfsUnder(in, now, nz, newTurfs);
        std::vector<Value> oldAreas = areasOf(oldTurfs), newAreas = areasOf(newTurfs);
        if (oldLoc && oldLoc->tag() == Tag::Area) oldAreas.push_back(from);
        if (holder && holder->tag() == Tag::Area) newAreas.push_back(toV);
        const bool sameZ = placed && !holder && nz == z;

        // what it leaves
        for (const Value& t : oldTurfs)
            if (!holds(newTurfs, t) && !askExit(t, toV)) return refused();
        const bool step = slide || (sameZ && in.movesByTile(a) && std::fabs(nx - x) <= sz && std::fabs(ny - y) <= sz);
        if (!holder && !step && offMap(nx, ny)) return refused();
        const bool boxedIn = oldLoc && !placed && oldLoc->tag() != Tag::Area;
        if (boxedIn && !askExit(from, toV)) return refused();
        std::vector<Value> touched = placed ? touching(oldTurfs, was) : std::vector<Value>();
        const std::vector<Value> ahead = holder ? std::vector<Value>() : touching(newTurfs, now);
        for (const Value& v : touched) {
            Atom* o = in.atomOf(v);
            if ((sameZ && holds(ahead, v) && now.touches(boxOf(in, o))) || (legacy && in.fillsTile(o))) continue;
            if (ProcInfo* p = in.moveProc(o, Interp::MoveProc::Uncross);
                p && !truthy(in.callFromNative(p, v, {self}, in.moveUsr())))
                return refused();
        }
        std::vector<Value> leftAreas;
        for (const Value& ar : oldAreas)
            if (!holds(newAreas, ar)) {
                if (!askExit(ar, toV)) return refused();
                leftAreas.push_back(ar);
            }

        // what it comes to
        if (holder && holder->tag() != Tag::Area && !askEnter(toV, from)) return refused();
        const double dx = nx - x, dy = ny - y;
        std::vector<Value> asked, askedThings, askedAreas, noTurfs, noAreas;
        std::vector<Refusal> met;
        auto ask = [&](const std::vector<Value>& turfs, const Box& box) {
            for (const Value& t : turfs) {
                if (holds(oldTurfs, t) || holds(asked, t)) continue;
                asked.push_back(t);
                if (askEnter(t, from)) continue;
                if (Value who = legacy ? standsFor(t) : t; who.bits() != t.bits())
                    met.push_back({who, boxOf(in, in.atomOf(t))});
                else
                    noTurfs.push_back(t);
            }
            for (const Value& v : touching(turfs, box)) {
                Atom* o = in.atomOf(v);
                if ((sameZ && was.touches(boxOf(in, o))) || (legacy && in.fillsTile(o)) || holds(askedThings, v))
                    continue;
                askedThings.push_back(v);
                if (!in.crossAllowed(a, o) && o->loc && o->loc->tag() == Tag::Turf) met.push_back({v, boxOf(in, o)});
            }
            for (const Value& ar : holder ? newAreas : areasOf(turfs)) {
                if (holds(oldAreas, ar) || holds(askedAreas, ar)) continue;
                askedAreas.push_back(ar);
                if (!askEnter(ar, from)) noAreas.push_back(ar);
            }
        };
        auto shut = [&](const Value& t) {
            Atom* ar = in.atomOf(t)->loc;
            return step && ar && holds(noAreas, Value::of(ar));
        };
        // How far a slide gets, by what refused it so far.
        double part = placed && !holder ? onMap(was, dx, dy) : 1;
        if (!step || holder) part = 1;
        auto shorten = [&] {
            const double before = part;
            for (const Refusal& r : met) part = std::min(part, reach(was, r.box, dx, dy));
            for (const Value& t : asked)
                if (holds(noTurfs, t) || shut(t)) part = std::min(part, reach(was, boxOf(in, in.atomOf(t)), dx, dy));
            return part < before;
        };
        ask(newTurfs, now);
        if (holder && !noAreas.empty()) return refused();
        // Stopped short it can be over a turf that the whole way would have passed.
        for (bool again = slide && (shorten() || part < 1); again && part > 0; again = shorten()) {
            const Box box = boxAt(in, a, x + dx * part, y + dy * part);
            std::vector<Value> over;
            turfsUnder(in, box, nz, over);
            ask(over, box);
        }

        // what is bumped: areas, things, turfs
        std::vector<Refusal> no;
        for (const Value& ar : noAreas) no.push_back({ar, Box(), false});
        auto later = [](const Refusal& p, const Refusal& q) { return idLess(q.who, p.who); };
        std::stable_sort(met.begin(), met.end(), later);
        no.insert(no.end(), met.begin(), met.end());
        const auto turfsFrom = long(no.size());
        for (const Value& t : asked)
            if (holds(noTurfs, t) || shut(t)) no.push_back({t, boxOf(in, in.atomOf(t))});
        std::sort(no.begin() + turfsFrom, no.end(), later);

        if (!no.empty() || part < 1) {
            stopped = true;
            if (slide) {
                for (Refusal& r : no)
                    if (r.boxed) r.at = reach(was, r.box, dx, dy);
                nx = x + dx * part;
                ny = y + dy * part;
            } else {
                part = 0;
            }
        }
        if (part > 0) {
            if (holder) {
                put(holder, 0, 0);
            } else {
                to = turfOver(nx, ny, nz);
                toV = Value::of(to);
                int tx, ty, tz;
                in.coordsOf(to, tx, ty, tz);
                put(to, nx - (tx - 1) * sz, ny - (ty - 1) * sz);
                x = nx, y = ny, z = nz;
            }
            placed = !holder;
        }
        if (!no.empty()) {
            Atom* at = a->loc;
            // An area that refused counts when one of its turfs is what stopped it.
            auto passed = [&](const Refusal& r) {
                if (r.boxed) return r.at > part;
                if (!slide) return false;
                for (const Refusal& t : no)
                    if (t.boxed && t.at <= part && in.atomOf(t.who)->loc == r.who.datum()) return false;
                return true;
            };
            std::vector<Value> bumped;
            for (size_t i = 0; i < no.size(); ++i) {
                const Refusal r = no[i];
                if (passed(r) || holds(bumped, r.who)) continue;
                bumped.push_back(r.who);
                if (a->deleted()) return part;
                Atom* o = in.atomOf(r.who);
                if (!o || o->deleted()) continue;
                if (ProcInfo* p = in.moveProc(a, Interp::MoveProc::Bump))
                    in.callFromNative(p, self, {r.who}, in.moveUsr());
                else
                    in.baseBump(a, o);
            }
            if (a->loc != at) return part;
        }
        if (part <= 0 || a->deleted()) return part;
        if (part < 1) {
            now = boxAt(in, a, nx, ny);
            newTurfs.clear();
            turfsUnder(in, now, nz, newTurfs);
            newAreas = areasOf(newTurfs);
        }

        std::vector<Value> crossed = holder ? std::vector<Value>() : touching(newTurfs, now);
        auto tell = [&](const Value& on, Interp::MoveProc what, std::vector<Value> args) {
            if (Atom* o = in.atomOf(on); o && !o->deleted()) {
                if (ProcInfo* p = in.moveProc(o, what))
                    in.callFromNative(p, on, std::move(args), in.moveUsr());
                else if (what == Interp::MoveProc::Entered || what == Interp::MoveProc::Exited)
                    in.basePassed(o, what, std::move(args));
            }
        };
        for (const Value& t : oldTurfs)
            if (!holds(newTurfs, t)) tell(t, Interp::MoveProc::Exited, {self, toV});
        if (boxedIn) tell(from, Interp::MoveProc::Exited, {self, toV});
        for (const Value& v : touched)
            if (!holds(crossed, v)) tell(v, Interp::MoveProc::Uncrossed, {self});
        for (const Value& ar : leftAreas)
            if (!holds(newAreas, ar)) tell(ar, Interp::MoveProc::Exited, {self, toV});
        for (const Value& t : newTurfs)
            if (!holds(oldTurfs, t)) tell(t, Interp::MoveProc::Entered, {self, from});
        if (holder && holder->tag() != Tag::Area) tell(toV, Interp::MoveProc::Entered, {self, from});
        for (const Value& v : crossed)
            if (!holds(touched, v)) tell(v, Interp::MoveProc::Crossed, {self});
        for (const Value& ar : newAreas)
            if (!holds(oldAreas, ar)) tell(ar, Interp::MoveProc::Entered, {self, from});
        if (a->loc != to) stopped = true;
        return part;
    }

private:
    double refused() {
        stopped = true;
        return 0;
    }

    // The turf it is on: the one under the south-west corner of its box.
    Atom* turfOver(double px, double py, int pz) const {
        const Box b = boxAt(in, a, px, py);
        return in.turfAt(std::clamp(int(std::floor(b.l / sz)) + 1, 1, std::max(1, in.maxX())),
                         std::clamp(int(std::floor(b.b / sz)) + 1, 1, std::max(1, in.maxY())), pz);
    }

    void put(Atom* loc, double sx, double sy) {
        in.setLoc(a, loc);
        PixelSpot spot;
        spot.stepX = float(sx), spot.stepY = float(sy);
        putSteps(in, a, spot);
    }

    bool askExit(const Value& on, const Value& to) {
        if (ProcInfo* p = in.moveProc(in.atomOf(on), Interp::MoveProc::Exit))
            return truthy(in.callFromNative(p, on, {self, to}, in.moveUsr()));
        return in.exitAllowed(in.atomOf(on), a, to);
    }
    bool askEnter(const Value& on, const Value& from) {
        if (ProcInfo* p = in.moveProc(in.atomOf(on), Interp::MoveProc::Enter))
            return truthy(in.callFromNative(p, on, {self, from}, in.moveUsr()));
        return in.enterAllowed(in.atomOf(on), a, from);
    }

    std::vector<Value> areasOf(const std::vector<Value>& turfs) const {
        std::vector<Value> out;
        for (const Value& t : turfs)
            if (Atom* ar = in.atomOf(t)->loc)
                if (Value v = Value::of(ar); !holds(out, v)) out.push_back(std::move(v));
        std::sort(out.begin(), out.end(), idLess);
        return out;
    }

    // The movables on those turfs that the box touches: objs before mobs, by \ref number.
    std::vector<Value> touching(const std::vector<Value>& turfs, const Box& box) const {
        std::vector<Value> out;
        bool twice = false;
        for (const Value& t : turfs)
            if (List* c = in.contentsOf(in.atomOf(t), false))
                for (const Value& v : *c) {
                    Atom* o = in.atomOf(v);
                    if (!o || o == a || !in.prog.types[o->vmFlags]->movable) continue;
                    if (o->loc == t.datum() && in.fillsTile(o)) {
                        out.push_back(v);
                    } else if (box.touches(boxOf(in, o))) {
                        out.push_back(v);
                        twice = true;
                    }
                }
        std::sort(out.begin(), out.end(), idLess);
        if (twice)
            out.erase(std::unique(out.begin(), out.end(),
                                  [](const Value& p, const Value& q) { return p.bits() == q.bits(); }),
                      out.end());
        return out;
    }

    // LEGACY: what is bumped for a turf that refuses. The turf outranks a dense thing standing on it.
    Value standsFor(const Value& turf) const {
        Atom* t = in.atomOf(turf);
        if (!flag(t, in.prog.nm.density))
            if (List* c = in.contentsOf(t, false))
                for (const Value& v : *c)
                    if (Atom* o = in.atomOf(v);
                        o && o != a && o->loc == t && in.prog.types[o->vmFlags]->movable && flag(o, in.prog.nm.density))
                        return v;
        return turf;
    }

    // The part of the way dx,dy that box b can go before it leaves the map.
    double onMap(const Box& b, double dx, double dy) const {
        const double right = in.maxX() * sz - b.r, up = in.maxY() * sz - b.t;
        double part = 1;
        if (dx > 0 && dx > right) part = std::min(part, std::max(0.0, right) / dx);
        if (dx < 0 && -dx > b.l) part = std::min(part, std::max(0.0, b.l) / -dx);
        if (dy > 0 && dy > up) part = std::min(part, std::max(0.0, up) / dy);
        if (dy < 0 && -dy > b.b) part = std::min(part, std::max(0.0, b.b) / -dy);
        return part;
    }

    // The part of the way dx,dy at which box b comes to touch box o.
    static double reach(const Box& b, const Box& o, double dx, double dy) {
        const double gx = dx > 0 ? o.l - b.r : b.l - o.r, gy = dy > 0 ? o.b - b.t : b.b - o.t;
        const double tx = gx > 0 && dx != 0 ? gx / std::fabs(dx) : 0, ty = gy > 0 && dy != 0 ? gy / std::fabs(dy) : 0;
        return std::min(1.0, std::max(tx, ty));
    }
};

}  // namespace

Value Interp::moveAtom(Atom* a, Atom* to, int dir, float stepX, float stepY) {
    if (!prog.types[a->vmFlags]->movable) return Value::number(0);
    const Value keep = Value::of(a), keepTo = to ? Value::of(to) : Value();
    const Value none;
    const UsrScope who(*this, a->tag() == Tag::Mob ? keep : moveUsr_ ? *moveUsr_ : none);
    if (!to) {  // only turns it
        if (dir) face(a, dir);
        return Value::number(0);
    }
    Move m(*this, a);
    const bool toTurf = to->tag() == Tag::Turf && to->tile;
    const Value home = a->loc && a->loc->tag() == Tag::Turf && a->loc->loc ? Value::of(a->loc->loc) : Value();
    if (toTurf ? false : to == a->loc || (to->tag() == Tag::Area && home.bits() == keepTo.bits())) {
        if (dir) face(a, dir);
        return Value::number(1);
    }
    if (to->tag() == Tag::Area) {
        face(a, dir ? dir : 2);
        const double part = m.go(0, 0, 0, to, false);
        return Value::number(part > 0 ? 1.0f : 0.0f);
    }
    if (!toTurf) {
        face(a, dir ? dir : 2);
        return Value::number(m.go(0, 0, 0, to, false) > 0 ? 1.0f : 0.0f);
    }

    const double sz = m.sz;
    int tx, ty, tz;
    coordsOf(to, tx, ty, tz);
    double nx = (tx - 1) * sz + stepX, ny = (ty - 1) * sz + stepY;
    const bool byTile = movesByTile(a);
    if (byTile) {
        // whole tiles, away from where it stands
        int ox = tx, oy = ty, oz = tz;
        if (m.placed) coordsOf(a->loc, ox, oy, oz);
        auto whole = [&](double d) { return (d < 0 ? std::floor(d / sz) : std::ceil(d / sz)) * sz; };
        m.x = (ox - 1) * sz, m.y = (oy - 1) * sz;
        nx = (tx - 1) * sz + whole(stepX), ny = (ty - 1) * sz + whole(stepY);
    }
    const bool near = m.placed && m.z == tz;
    const double dx = near ? nx - m.x : 0, dy = near ? ny - m.y : 0;
    if (near && dx == 0 && dy == 0) {
        if (dir) face(a, dir);
        if (byTile) return Value::number(1);
        PixelSpot spot;
        spot.stepX = float(nx - (tx - 1) * sz), spot.stepY = float(ny - (ty - 1) * sz);
        putSteps(*this, a, spot);
        return Value::number(1);
    }
    const float far = float(std::max(std::fabs(dx), std::fabs(dy)));
    const bool jump = !near || far > std::max(float(sz), float(numAt(a, boxSlots().stepSize)));
    int turn = dir;
    if (!turn && m.placed) {
        int ox, oy, oz;
        coordsOf(a->loc, ox, oy, oz);
        turn = near ? heading(dx, dy) : heading(tx - ox, ty - oy);
    }
    if (jump || !byTile) face(a, turn ? turn : 2);
    if (jump) {
        if (m.offMap(nx, ny)) return Value::number(0);
        return Value::number(m.go(nx, ny, tz, nullptr, false) > 0 ? 1.0f : 0.0f);
    }
    if (byTile) {  // a tile at a time
        double moved = 0;
        const double sx = m.x, sy = m.y, n = std::round(far / sz);
        for (double i = 1; i <= n && !m.stopped && !a->deleted(); ++i) {
            const double px = sx + std::trunc(dx / sz * i / n) * sz, py = sy + std::trunc(dy / sz * i / n) * sz;
            const double part = std::max(std::fabs(px - m.x), std::fabs(py - m.y));
            face(a, dir ? dir : heading(px - m.x, py - m.y));
            if (m.go(px, py, tz, nullptr, false) <= 0) break;
            moved += part;
        }
        return Value::number(float(moved));
    }
    // A slide, in steps no longer than its box or a tile.
    const Box b = boxAt(*this, a, m.x, m.y);
    const double ex = nx, ey = ny;
    const double wx = std::clamp(b.r - b.l, 1.0, sz), wy = std::clamp(b.t - b.b, 1.0, sz);
    double moved = 0;
    while (!m.stopped && !a->deleted()) {
        const double rx = ex - m.x, ry = ey - m.y;
        double piece = 1;
        if (std::fabs(rx) > wx) piece = std::min(piece, wx / std::fabs(rx));
        if (std::fabs(ry) > wy) piece = std::min(piece, wy / std::fabs(ry));
        const bool last = piece >= 1;
        const double went = m.go(last ? ex : m.x + rx * piece, last ? ey : m.y + ry * piece, tz, nullptr, true);
        moved += went * piece * std::max(std::fabs(rx), std::fabs(ry));
        if (last) break;
    }
    return Value::number(float(moved));
}

// The turf of an area a movable put in it lands on: the first, in map order, whose Enter takes it.
Atom* Interp::placementTurf(Atom* area, Atom* mover) {
    std::vector<std::pair<uint32_t, Value>> cand;
    if (List* turfs = contentsOf(area, false))
        for (const Value& v : *turfs)
            if (Atom* t = atomOf(v); t && t->tag() == Tag::Turf && t->tile) cand.emplace_back(t->tile, v);
    std::sort(cand.begin(), cand.end(), [](const auto& p, const auto& q) { return p.first < q.first; });
    const Value keep = Value::of(mover), none;
    const UsrScope who(*this, mover->tag() == Tag::Mob ? keep : none);
    for (const auto& c : cand) {
        Atom* t = atomOf(c.second);
        ProcInfo* p = moveProc(t, MoveProc::Enter);
        if (p ? truthy(callFromNative(p, c.second, {keep, Value()}, moveUsr())) : enterAllowed(t, mover, Value()))
            return t;
    }
    return nullptr;
}

}  // namespace within::vm
