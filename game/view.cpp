// The per-tick view diff: which movables each client can see, and what changed since it last heard. A mob
// that comes into view is introduced with its appearance and an enter record; one that stays is updated by its
// pose; one that leaves is retracted.
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <cstdlib>
#include <cstring>
#include <set>

#include "core/devenv.h"
#include "game.h"

namespace within::game {

namespace {

int16_t pixelVar(const Value& v) {
    return v.isNumber() ? int16_t(std::clamp(v.num(), -32768.0f, 32767.0f)) : int16_t(0);
}

}  // namespace

// The tiles a client holds movables on (1-based, inclusive): two past the view on every side of the eye, a window
// that keeps its width where it starts at the map's first tile. A movable inside stays known until it leaves it,
// not the view.
void Game::mobWindow(const Session& s, int eyeX, int eyeY, int& x0, int& y0, int& x1, int& y1) {
    ViewExtent e = viewExtent(&s);
    auto span = [&](int eye, int lo, int hi, int mx, int& l, int& h) {
        l = std::max(eye - lo - 2, 1);
        h = std::min(l + lo + hi + 4, std::max(mx, 1));
    };
    span(eyeX, e.loX, e.hiX, interp_->maxX(), x0, x1);
    span(eyeY, e.loY, e.hiY, interp_->maxY(), y0, y1);
}

// The movables a client at this eye holds, in the order the walk meets them.
std::vector<Value> Game::viewSet(const Session& s, int eyeX, int eyeY, int cz, const Atom* exclude) {
    std::vector<Placed> at;
    placedAround(s, eyeX, eyeY, cz, exclude, at);
    std::vector<Value> out;
    out.reserve(at.size());
    for (const Placed& p : at) out.push_back(Value::of(p.atom));
    return out;
}

// As viewSet, with where each stands.
void Game::placedAround(const Session& s, int eyeX, int eyeY, int cz, const Atom* exclude, std::vector<Placed>& out) {
    vm::Interp& in = *interp_;
    int x0, y0, x1, y1;
    mobWindow(s, eyeX, eyeY, x0, y0, x1, y1);
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            if (Atom* t = in.turfAt(x, y, cz); t && t->contents.isList()) placedOn(t, x, y, cz, exclude, out);
        }
    }
}

// The movables that stand on a tile that has a contents list, but for `exclude`.
void Game::placedOn(Atom* turf, int x, int y, int z, const Atom* exclude, std::vector<Placed>& out) {
    vm::Interp& in = *interp_;
    for (const Value& v : *turf->contents.list()) {
        Atom* a = in.atomOf(v);
        if (!a || a->loc != turf || a == exclude || a->deleted()) continue;
        const int k = in.atomKindOf(a);
        if (k == 3 || k == 4) out.push_back({a, x, y, k == 4, z});
    }
}

// Starts what is kept by tile again when the map was changed: its numbers name other places.
void Game::mapSync() {
    vm::Interp& in = *interp_;
    if (tiles_ && tilesOf_ == in.gridGen()) return;
    tiles_.reset(static_cast<TileMark*>(std::calloc(std::max<size_t>(in.gridSize(), 1), sizeof(TileMark))));
    if (!tiles_) throw std::bad_alloc();
    tilesN_ = in.gridSize(), tilesOf_ = in.gridGen();
    tilesGen_++;
    bareTiles_.clear();
    sigCache_.assign(in.gridSize(), {});
}

// Brings the tile marks up to date with what was reported.
void Game::tilesSync() {
    vm::Interp& in = *interp_;
    mapSync();
    sigDrain();
    if (bareAt_ == List::hooks) return;
    bareAt_ = List::hooks;
    std::erase_if(bareTiles_, [&](uint32_t cell) {
        const Atom* t = in.gridAt(cell);
        if (t && !t->contents.isList()) return false;
        tileChanged(cell);
        return true;
    });
}

// Watches what comes to a tile and leaves it.
void Game::tileWatch(uint32_t cell) {
    TileMark& m = tiles_[cell];
    if (m.watched) return;
    m.watched = 1, m.mint = 0;
    const Atom* t = interp_->gridAt(cell);
    if (t && t->contents.isList())
        watchFor(t->contents.list(), &m);
    else
        bareTiles_.push_back(cell);
}

// A change of the thing `e` is of, on this tile, is one of the tile. A thing with no entry cannot be watched: its tile is
// looked at every time.
void Game::tileThing(uint32_t cell, const SigEntry* e) {
    if (!e) return tileChanged(cell);
    const_cast<SigEntry*>(e)->cell = cell + 1, const_cast<SigEntry*>(e)->is = SigEntry::Is::Thing;
    if (e->mintDep) tiles_[cell].mint = 1;
}

Atom* Game::turfOfCell(uint32_t cell) const {
    const uint32_t w = uint32_t(interp_->maxX()), h = uint32_t(interp_->maxY());
    return interp_->turfAt(int(cell % w) + 1, int(cell / w % h) + 1, int(cell / (w * h)) + 1);
}

// Notes the turfs an atom's vis_contents names now, itself or by way of what it shows.
void Game::nameFrom(Atom* holder) {
    if (!holder || holder->deleted()) return;
    const List* items = visContents(holder);
    if (!items) return;
    vm::Interp& in = *interp_;
    for (const Value& v : *items) {
        Atom* a = in.atomOf(v);
        if (!a || a->deleted()) continue;
        const int kind = in.atomKindOf(a);
        if (kind == 3 || kind == 4) {
            if (holdsVis(a) && named_.through.insert(a).second) nameFrom(a);
            continue;
        }
        if (kind != 1 || !a->tile) continue;
        int x = 0, y = 0, z = 0;
        in.coordsOf(a, x, y, z);
        const uint32_t cell = uint32_t(a->tile - 1);
        if (!named_.near(x, y, z) && named_.known.insert(cell).second) named_.cells.push_back(cell);
    }
}

// The turfs a thing's vis_contents names, itself or by way of what it shows.
std::vector<const Atom*> Game::namesOfRaw(const Value& holder) {
    std::vector<const Atom*> out;
    std::vector<Value> met{holder};
    for (size_t i = 0; i < met.size(); i++) {
        const Value items = varOf(met[i], "vis_contents");
        if (!items.isList()) continue;
        for (const Value& v : *items.list()) {
            const Atom* a = interp_->atomOf(v);
            if (!a || a->deleted()) continue;
            const int kind = interp_->atomKindOf(a);
            if (kind == 1) out.push_back(a);
            if (kind != 3 && kind != 4) continue;
            if (std::none_of(met.begin(), met.end(), [&](const Value& m) { return m.identical(v); })) met.push_back(v);
        }
    }
    return out;
}

// Whether the turf on a tile names one that is not in the eye's view (named_).
bool Game::namesOut(uint32_t cell) {
    const Atom* t = interp_->gridAt(cell);
    if (!t) return false;
    SigEntry* e = sigParts(Value::of(const_cast<Atom*>(t)), kHaveNames);
    if (!e) return true;
    e->is = SigEntry::Is::Turf, e->cell = cell + 1;
    return std::any_of(e->names.begin(), e->names.end(), [&](const Atom* named) {
        int x = 0, y = 0, z = 0;
        interp_->coordsOf(named, x, y, z);
        return named->tile && !named_.near(x, y, z);
    });
}

// Whether it is known that no turf in the eye's view (named_) names one outside of it.
bool Game::turfsNameNone(Session& s) {
    tilesSync();
    Session::Naming& n = s.naming;
    const Named& v = named_;
    if (n.map != tilesGen_ || n.z != v.z || n.x0 != v.x0 || n.y0 != v.y0 || n.x1 != v.x1 || n.y1 != v.y1) {
        n.known = false;
        n.x0 = v.x0, n.y0 = v.y0, n.x1 = v.x1, n.y1 = v.y1, n.z = v.z, n.map = tilesGen_, n.since = tick_;
        return false;
    }
    const uint32_t w = uint32_t(interp_->maxX()), h = uint32_t(interp_->maxY());
    if (n.known && n.at >= turfLogFrom_) {
        for (; n.at < turfLogEnd(); n.at++) {
            const uint32_t c = turfLog_[size_t(n.at - turfLogFrom_)];
            if (!v.near(int(c % w) + 1, int(c / w % h) + 1, int(c / (w * h)) + 1)) continue;
            std::erase(n.out, c);
            if (namesOut(c)) n.out.push_back(c);
        }
    } else if (n.since != tick_) {
        n.at = turfLogEnd();
        n.out.clear();
        for (int y = v.y0; y <= v.y1; y++)
            for (int x = v.x0; x <= v.x1; x++)
                if (const uint32_t c = uint32_t(((v.z - 1) * int(h) + y - 1) * int(w) + x - 1); namesOut(c))
                    n.out.push_back(c);
        n.known = true;
    } else {
        return false;
    }
    return n.out.empty();
}

// Starts named_ for an eye with what the screen and the turfs in view name: what stands on a named turf reaches the
// client as if it were in view, at its own place, in the tick that names it. The caller adds what movables name. The
// screen is read live, as its entries may name deleted objects, but with `screenTold`: screenDrive() has just gone
// through it. An eye on no level of the map has no view.
void Game::nameTurfs(Session& s, int eyeX, int eyeY, int cz, bool screenTold) {
    vm::Interp& in = *interp_;
    named_.cells.clear(), named_.known.clear(), named_.through.clear();
    named_.z = cz;
    mobWindow(s, eyeX, eyeY, named_.x0, named_.y0, named_.x1, named_.y1);
    const Session::ScreenSeen& seen = s.screenSeen;
    const bool none = screenTold && !seen.stale && seen.whole && !seen.holds;  // nothing on it names a thing
    if (!none || sigVerifying()) {
        if (const Value screen = s.client.isHeap() ? varOf(s.client, "screen") : Value(); screen.isList())
            for (const Value& v : *screen.list()) nameFrom(in.atomOf(v));
        if (none && !(named_.cells.empty() && named_.through.empty())) sigMismatch("screen holder", s.client);
    }
    if (!onLevel(cz)) return;
    const bool quiet = turfsNameNone(s);
    if (quiet && !sigVerifying()) return;
    const size_t before = named_.cells.size();
    auto turf = [&](Atom* t) {
        int x = 0, y = 0, z = 0;
        if (t && !t->deleted()) in.coordsOf(t, x, y, z);
        if (named_.near(x, y, z)) nameFrom(t);
    };
    // Keep the map's traversal order. A cell can acquire a different turf or new contents between walks.
    if (s.visTurfCells.empty() && !s.visTurfItems.empty()) {
        s.visTurfCells.reserve(s.visTurfItems.size());
        for (const auto& kv : s.visTurfItems) s.visTurfCells.push_back(kv.first);
    }
    for (uint32_t cell : s.visTurfCells)
        if (cell < in.gridSize()) turf(in.gridAt(cell));
    for (uint32_t cell : s.visTurfPending)
        if (cell < in.gridSize()) turf(in.gridAt(cell));
    // Those visWindow() has not told of: all of a new window, and what the view has beyond the window.
    const bool told = s.win == s.visWin && cz == s.win.z;
    const int wx0 = s.win.x0 + 1, wy0 = s.win.y0 + 1, wx1 = s.win.x0 + s.win.sx, wy1 = s.win.y0 + s.win.sy;
    if (!told || named_.x0 < wx0 || named_.x1 > wx1 || named_.y0 < wy0 || named_.y1 > wy1)
        for (int y = named_.y0; y <= named_.y1; y++)
            for (int x = named_.x0; x <= named_.x1; x++)
                if (!told || x < wx0 || x > wx1 || y < wy0 || y > wy1) turf(in.turfAt(x, y, cz));
    if (quiet && named_.cells.size() != before) sigMismatch("named turf", s.client);
}

bool Game::isSessionMob(const Value& v) const {
    for (const auto& kv : sessions_)
        if (kv.second->phase != Session::Phase::Closed && kv.second->mob.isHeap() && v.identical(kv.second->mob))
            return true;
    return false;
}

// The other players' mobs inside the eye's view, in the order the view walk meets them.
std::vector<Value> Game::otherPlayersInView(const Session& s, int eyeX, int eyeY, int z) {
    std::vector<Value> out;
    Atom* own = interp_->atomOf(s.mob);
    for (const Value& v : viewSet(s, eyeX, eyeY, z, own))
        if (interp_->atomKindOf(interp_->atomOf(v)) == 4 && isSessionMob(v)) out.push_back(v);
    return out;
}

// An atom's facing. A type the compiler gave no `dir` slot keeps it here.
uint8_t Game::dirOf(const Value& obj) const {
    Value dv = varOf(obj, "dir");
    if (dv.isNumber() && dv.num() != 0) return uint8_t(dv.num());
    auto it = dirSide_.find(obj.isHeap() ? obj.ptr() : nullptr);
    return it != dirSide_.end() ? it->second : uint8_t(2);
}

void Game::setDir(const Value& obj, uint8_t dir) {
    if (!obj.isHeap()) return;
    Datum* d = obj.datum();
    const DmString* n = interned("dir");
    if (n && d->type()->slotOf(n) != ObjType::kNoSlot)
        d->set(d->type()->slotOf(n), Value::number(float(dir)));
    else
        dirSide_[obj.ptr()] = dir, dirSideGen_++;
}

std::string Game::iconStateOf(const Value& obj) const {
    Value v = varOf(obj, "icon_state");
    return v.isString() ? std::string(v.str()->view()) : std::string();
}

// A mob that has just come into the session's view.
void Game::enterMob(Session& s, const Value& o) {
    EyeMobRec r = introduceMob(s, o);
    MobTick::Rec m{r.id, r.netid, true, true, true, true, r.x, r.y, r.z, r.dir, r.appid, {}};
    std::memcpy(m.px, r.px, sizeof m.px);
    s.mobTick.recs.push_back(m);
}

// Sends a mob's appearance, starts tracking it, and returns the records that announce it.
EyeMobRec Game::introduceMob(Session& s, const Value& o) {
    Atom* a = interp_->atomOf(o);
    int x = 0, y = 0, z = 0;
    interp_->coordsOf(a, x, y, z);
    uint32_t ref = uint32_t(mobOrdFor(o));
    uint16_t netid = netidFor(o);
    uint8_t dir = dirOf(o);
    // The appearance is shared by content, as for an obj: a mob that returns to view wearing something else is
    // named by a new id, since a client keeps the first definition it was given of an id.
    const Look& look = lookOf(o, kLookAtom);
    const uint32_t appid = look.appid;
    sendMissing(s, look);
    EyeMobRec rec;
    rec.id = ref, rec.netid = netid, rec.x = x, rec.y = y, rec.z = z, rec.dir = dir, rec.appid = appid;
    rec.px[0] = pixelVar(varOf(o, "pixel_x")), rec.px[1] = pixelVar(varOf(o, "pixel_y"));
    rec.px[2] = pixelVar(varOf(o, "pixel_w")), rec.px[3] = pixelVar(varOf(o, "pixel_z"));
    rec.dirAppr = rec.pixel = true;
    ViewEnt e;
    e.obj = o;
    e.slot = ref;
    e.ref = netid;
    e.x = x, e.y = y, e.z = z;
    e.dir = dir;
    e.isMob = true;
    e.appid = appid;
    e.met = walkNo_;
    remember(e);
    s.view.push_back(std::move(e));
    chainMeet(s, o, 3, ref, netid);
    return rec;
}

// The slot and key an obj made after the map loaded is announced under. An obj that left the window alive and comes
// back is therefore announced under the same ids.
Session::CreatedId Game::objIdFor(const Atom* a) {
    Session::CreatedId id;
    id.slot = a->id() + objSlotShift_;
    // A made obj carries its own creation number as its key, so a client that holds the slot's old atom tears it down.
    // One made before numbering began (0) is keyed by its place in the table.
    id.ref = a->netSeq() != 0 ? uint16_t(a->netSeq()) : uint16_t(id.slot + uint32_t(placedCount(true)) + 2);
    return id;
}

// An obj that has come into view: its appearance (children first), then its placement is sent by the
// caller. An obj that left alive and returns takes its old ids; one that a flick() already named takes the ids
// that flick used.
void Game::enterObj(Session& s, const Value& o) {
    Atom* a = interp_->atomOf(o);
    int x = 0, y = 0, z = 0;
    interp_->coordsOf(a, x, y, z);
    Session::CreatedId id;
    auto fl = s.flickIds.find(o.ptr());
    if (fl != s.flickIds.end()) {
        id = fl->second;
        s.flickIds.erase(fl);
    } else {
        id = objIdFor(a);
    }
    // The appearance is shared by content: objs that look alike name one id, sent once.
    const Look& look = lookOf(o, kLookAtom);
    id.appid = look.appid;
    sendMissing(s, look);
    ViewEnt e;
    e.obj = o;
    e.slot = id.slot;
    e.ref = id.ref;
    e.x = x, e.y = y, e.z = z;
    e.dir = dirOf(o);
    e.isMob = false;
    e.appid = id.appid;
    e.met = walkNo_;
    remember(e);
    s.view.push_back(std::move(e));
    chainMeet(s, o, 2, id.slot, id.ref);
}

// A same-tile position cancels an active glide. Announce only newly tracked
// objects here. poseUpdate already sent moves for the others, and a crowded
// view can span multiple packets where coalescing cannot remove duplicates.
void Game::sendNewObjects(Session& s, size_t first) {
    std::vector<InViewObj> recs;
    for (size_t i = first; i < s.view.size(); ++i) {
        const ViewEnt& e = s.view[i];
        if (e.isMob) continue;
        Atom* a = interp_->atomOf(e.obj);
        InViewObj r;
        r.slot = e.slot, r.ref = e.ref, r.appid = e.appid, r.dir = e.dir;
        r.x = e.x, r.y = e.y, r.z = e.z;
        if (a) {
            int x = 0, y = 0, z = 0;
            interp_->coordsOf(a, x, y, z);
            if (x >= 1) r.x = x, r.y = y, r.z = z;
            r.pixelX = pixelVar(varOf(e.obj, "pixel_x"));
            r.pixelY = pixelVar(varOf(e.obj, "pixel_y"));
            r.pixelW = pixelVar(varOf(e.obj, "pixel_w"));
            r.pixelZ = pixelVar(varOf(e.obj, "pixel_z"));
        }
        recs.push_back(r);
    }
    if (recs.empty()) return;
    std::sort(recs.begin(), recs.end(), [](const InViewObj& a, const InViewObj& b) { return a.slot < b.slot; });
    for (auto& c : inView08Chunks(recs)) sendFrame(s, ft::InView, c);
}

// The player's own sprite changed (icon_state or what it wears): a new appearance, and the rebinding of the
// player's own atom to it.
// What of the player's own mob's look the client must be re-told when it changes: the state and the icon it wears.
std::string Game::ownIconKey(const Value& mob) {
    return iconStateOf(mob) + '|' + std::to_string(liveIconResId(mob, 0xffffffffu));
}

void Game::ownRemint(Session& s) {
    const Pose p = poseNow(s.mob);
    if (s.ownSeeded && p.stamp && p.stamp == s.lastOwnPose) return;
    s.lastOwnPose = p.stamp;
    std::string icon = ownIconKey(s.mob);
    const uint8_t dir = p.dir;
    const int16_t(&px)[4] = p.px;
    const uint64_t sig = p.sig;
    const bool redressed = p.ov != s.lastOwnOvSig;
    s.lastOwnOvSig = p.ov;
    if (!s.ownSeeded) {
        s.ownSeeded = true;
        s.lastOwnIcon = icon, s.lastOwnSig = sig, s.lastOwnDir = dirSig(s.mob.datum());
        std::memcpy(s.lastOwnPx, px, sizeof px);
        return;
    }
    // The world turned the body (a DM `dir =`): the client hears the facing and an appearance that carries it.
    const bool turned = dir != s.ms.lastDir;
    const bool restyled = icon != s.lastOwnIcon || redressed || sig != s.lastOwnSig || turned;
    const bool moved = std::memcmp(px, s.lastOwnPx, sizeof px) != 0;
    if (!restyled && !moved) return;
    if (turned) s.ms.lastDir = dir;
    s.lastOwnIcon = icon, s.lastOwnSig = sig, s.lastOwnDir = dirSig(s.mob.datum());
    std::memcpy(s.lastOwnPx, px, sizeof px);
    // A transform or pixel offset set on the player's body reaches the client here: an animate() chain ends on the
    // appearance it names, but the body stays on what it was last bound to.
    uint32_t cow = s.ms.bound;
    if (restyled) {
        std::vector<Bytes> kids;
        OvSink sink = sinkFor(s, kids);
        Bytes body = ownMobBody(s, 0, &sink);
        Bytes content(body.begin() + 4, body.end());
        cow = ownApprId(s, content);
        for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(cow >> (8 * i));
        for (const Bytes& k : kids) sendFrame(s, ft::Appearance, k);
        if (!appr_.wasSent(s.apprKey(), cow)) sendFrame(s, ft::Appearance, body);
        appr_.markSent(s.apprKey(), cow);
        s.ms.mob26 = body;
    }
    // A body the client does not hold (it is inside a container) has no record to update; the look is kept for the
    // record that introduces it again.
    if (s.ms.selfHeld) {
        MobTick::Rec m{uint32_t(s.ms.selfRef), s.ms.selfNetid, false, turned, restyled, moved, 0, 0, 1, dir, cow, {}};
        std::memcpy(m.px, px, sizeof m.px);
        s.mobTick.recs.push_back(m);
    }
    s.ms.bound = cow;
}

// The eye tile for a body standing at (x, y): pinned to the middle of a map the view covers, else on the body.
void Game::eyeFor(const Session& s, int x, int y, int& eyeX, int& eyeY) {
    ViewExtent view = viewExtent(&s);
    auto axis = [&](int v, int mx, int span) { return mx <= 0 || span < mx ? v : mx / 2 + 1; };
    eyeX = axis(x, dmb_->grid.maxX, view.width()), eyeY = axis(y, dmb_->grid.maxY, view.height());
}

// The view parameters a pose frame for `mob` carries.
ActEnv Game::ownEnv(const Session& s, const Value& mob) {
    ActEnv env;
    env.iconSize = iconSize();
    env.maxX = interp_->maxX(), env.maxY = interp_->maxY();
    ViewExtent view = viewExtent(&s);
    env.scrollX = env.maxX > view.width(), env.scrollY = env.maxY > view.height();
    Value v = varOf(mob, "appearance_flags");
    if (v.isNumber()) env.apprFlags = uint32_t(std::max(int(v.num()), 0));
    v = varOf(mob, "glide_size");
    if (v.isNumber()) env.glideSize = v.num();
    fillVision(mob, env);
    return env;
}

// The mob's sight, see_in_dark and see_invisible, as the client is told them.
void Game::fillVision(const Value& mob, ActEnv& env) {
    Value v = varOf(mob, "sight");
    env.sight = v.isNumber() ? uint32_t(std::max(int(v.num()), 0)) : 0;
    auto num8 = [&](Name n, uint8_t def) {
        Value w = varOf(mob, n);
        return w.isNumber() ? uint8_t(std::clamp(int(w.num()), 0, 255)) : def;
    };
    env.seeInDark = num8("see_in_dark", 2);
    env.seeInvisible = num8("see_invisible", 0);
}

void Game::visionDiff(Session& s) {
    Atom* a = interp_->atomOf(s.mob);
    if (!a || a->deleted()) return;
    ActEnv env;
    fillVision(s.mob, env);
    auto& sv = s.sentVision;
    if (!sv.sightKnown || sv.sight != env.sight) {
        sv.sightKnown = true, sv.sight = env.sight;
        sendFrame(s, ft::WorldState, sightBody(env));
    }
    if (!sv.visionKnown || sv.seeInDark != env.seeInDark || sv.seeInvisible != env.seeInvisible) {
        sv.visionKnown = true, sv.seeInDark = env.seeInDark, sv.seeInvisible = env.seeInvisible;
        sendFrame(s, ft::WorldState, visionBody(env));
    }
}

// Where the view stands. A body inside an obj (a locker, a cryo tube, a mech, a disposal pipe) or a mob sees from the
// outermost turf it is on, and its eye block names that outermost container; a client.eye the world set to another
// atom wins, and the view is centred on the turf that atom is on. A body inside nothing that reaches a turf has no
// view.
EyeSpot Game::eyeSpot(Session& s) {
    EyeSpot sp;
    vm::Interp& in = *interp_;
    Atom* mob = in.atomOf(s.mob);
    if (!mob) return sp;
    auto outermost = [&](Atom* a) {
        for (int d = 0; a->loc && in.atomKindOf(a->loc) >= 3 && d < 64; d++) a = a->loc;
        return a;
    };
    sp.cont = mob->loc && in.atomKindOf(mob->loc) >= 3;
    Atom* top = outermost(mob);
    in.coordsOf(top, sp.mapX, sp.mapY, sp.mapZ);
    sp.mapValid = sp.mapX >= 1;
    if (!sp.mapValid) sp.mapX = sp.mapY = sp.mapZ = 0;
    Value eyeVar = s.client.isHeap() ? varOf(s.client, "eye") : Value();
    Atom* ea = eyeVar.identical(s.eyeStale) ? nullptr : in.atomOf(eyeVar);
    if (ea && ea != mob && !ea->deleted()) {
        Atom* et = outermost(ea);
        const int k = in.atomKindOf(et);
        int ex = 0, ey = 0, ez = 0;
        in.coordsOf(et, ex, ey, ez);
        if (ex >= 1 && (k == 1 || k == 3 || k == 4)) {
            sp.turf = true;
            sp.x = ex, sp.y = ey, sp.z = ez;
            sp.kind = 0;
            sp.type = k == 1 ? 1 : k == 3 ? 2 : 3;
            if (k != 1) sp.atom = Value::of(et);
            if (!sp.mapValid) sp.mapX = ex, sp.mapY = ey, sp.mapZ = ez;
            return sp;
        }
    }
    if (!sp.mapValid) return sp;
    sp.turf = true;
    sp.x = sp.mapX, sp.y = sp.mapY, sp.z = sp.mapZ;
    if (sp.cont) {
        sp.kind = 0;
        sp.container = true;
        sp.type = in.atomKindOf(top) == 4 ? 3 : 2;
        sp.atom = Value::of(top);
    }
    return sp;
}

// What the eye block names for `sp`, and the client's entry for the named obj or mob (null for a turf, or an atom the
// client does not hold).
EyeSel Game::eyeSel(Session& s, const EyeSpot& sp, const ViewEnt*& named) {
    EyeSel sel;
    named = nullptr;
    if (sp.kind != 0) return sel;
    if (sp.type != 1)
        for (const ViewEnt& e : s.view)
            if (e.obj.identical(sp.atom)) named = &e;
    sel.named = true;
    sel.type = sp.type;
    if (sp.type == 1) {
        sel.value =
            uint32_t((sp.z - 1) * dmb_->grid.maxX * dmb_->grid.maxY + (sp.y - 1) * dmb_->grid.maxX + (sp.x - 1));
        sel.turf = true;
    } else if (named) {
        sel.value = named->slot;
    }
    if (!sp.container && sp.type != 3) sel.flagLow = 4;
    return sel;
}

// The client's view is emptied: the body is on no turf. The mobs it holds are dropped with no retraction; the objs
// are torn down in one 0x08 when `objs` says the client held them (they return as new ones when a turf does).
void Game::clearView(Session& s, bool objs) {
    s.walk.stands = false;
    if (objs) {
        std::vector<std::pair<uint32_t, uint16_t>> gone;
        for (const ViewEnt& e : s.view) {
            if (e.isMob) continue;
            gone.push_back({e.slot, e.ref});
        }
        for (size_t at = 0; at < gone.size(); at += 255) {
            std::vector<std::pair<uint32_t, uint16_t>> chunk(gone.begin() + long(at),
                                                             gone.begin() + long(std::min(at + 255, gone.size())));
            sendFrame(s, ft::InView, inView08Clear(chunk));
        }
        // What the screen shows is told again
        for (auto& e : s.screen) e.vis.clear();
    }
    s.view.erase(std::remove_if(s.view.begin(), s.view.end(), [&](const ViewEnt& e) { return e.isMob || objs; }),
                 s.view.end());
    sendFrame(s, ft::WorldState, Bytes(12, 0));
}

// Follows the world moving the player to another body (client.mob, mob.key, Logout/Login). The body the player left
// stays in view as an ordinary mob under the ids it had; the new one is self, so it leaves the view without a
// retraction. A body on no turf is announced at tile 0,0,0 and placed by viewDiff once it is put on one. Returns
// whether the mob changed.
bool Game::syncMob(Session& s) {
    if (s.phase != Session::Phase::Live || !s.client.isHeap()) return false;
    vm::Interp& in = *interp_;
    Value cur = varOf(s.client, "mob");
    if (!cur.isHeap() || cur.identical(s.mob)) return false;
    Atom* ca = in.atomOf(cur);
    if (!ca || ca->deleted()) return false;
    Value old = s.mob;
    const int oldRef = s.ms.selfRef;
    const uint16_t oldNetid = s.ms.selfNetid;
    const uint32_t oldAppid = s.ms.bound;
    s.mob = cur;
    s.walk.stands = false;
    // A body the client already holds is introduced by the eye alone, under the appearance it has.
    uint32_t heldAppid = 0;
    bool held = false;
    for (const ViewEnt& e : s.view)
        if (e.obj.identical(cur)) held = true, heldAppid = e.appid;
    s.view.erase(std::remove_if(s.view.begin(), s.view.end(), [&](const ViewEnt& e) { return e.obj.identical(cur); }),
                 s.view.end());
    if (Atom* oa = in.atomOf(old); oa && !oa->deleted()) {
        int ox = 0, oy = 0, oz = 0;
        in.coordsOf(oa, ox, oy, oz);
        if (ox >= 1) {
            ViewEnt e;
            e.obj = old;
            e.slot = uint32_t(oldRef);
            e.ref = oldNetid;
            e.x = ox, e.y = oy, e.z = oz;
            e.dir = dirOf(old);
            e.isMob = true;
            e.appid = oldAppid;
            remember(e);
            s.view.push_back(std::move(e));
        }
    }

    s.eyeStale = varOf(s.client, "eye");
    const EyeSpot sp = eyeSpot(s);
    const bool onTurf = sp.turf;
    int x = sp.mapX, y = sp.mapY, z = sp.mapZ;
    int eyeX = 1, eyeY = 1;
    uint16_t wz = 0;
    if (onTurf) {
        eyeFor(s, sp.x, sp.y, eyeX, eyeY);
        wz = uint16_t(std::max(z - 1, 0));
        slideWindow(s, eyeX, eyeY, sp.z);
        if (sp.type == 2) {  // an obj the eye names is in the client's table before the frame that names it
            bool tracked = false;
            for (const ViewEnt& e : s.view) tracked = tracked || e.obj.identical(sp.atom);
            if (!tracked) {
                const size_t first = s.view.size();
                enterObj(s, sp.atom);
                sendNewObjects(s, first);
            }
        }
    } else {
        x = y = 1;
    }
    int ref = mobOrdFor(cur);
    uint16_t netid = netidFor(cur);
    s.ms.selfRef = ref, s.ms.selfNetid = netid;
    Bytes r71;
    put32(r71, uint32_t(ref));
    sendFrame(s, ft::Signal71, r71);

    std::vector<Bytes> kids;
    OvSink sink = sinkFor(s, kids);
    Bytes body = ownMobBody(s, 0, &sink);
    Bytes content(body.begin() + 4, body.end());
    uint32_t cow = ownApprId(s, content);
    for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(cow >> (8 * i));
    if (!held) {
        for (const Bytes& k : kids) sendFrame(s, ft::Appearance, k);
        if (!appr_.wasSent(s.apprKey(), cow)) sendFrame(s, ft::Appearance, body);
        appr_.markSent(s.apprKey(), cow);
    } else {
        cow = heldAppid;
    }

    uint8_t dir = dirOf(cur);
    int16_t px[4];
    readPixels(cur, px);
    if (onTurf) {
        // The eye's frame also carries what the jump does to the mobs the client holds: the ones it drops and the
        // ones it adds, with no retraction frames of their own.
        std::vector<std::pair<uint32_t, uint16_t>> gone;
        std::vector<EyeMobRec> recs;
        eyeJump(s, eyeX, eyeY, sp.z, false, gone, recs);
        if (!held && !sp.cont) {
            EyeMobRec self;
            self.id = uint32_t(ref), self.netid = netid, self.x = x, self.y = y, self.z = z, self.dir = dir;
            self.appid = cow, self.dirAppr = self.pixel = true;
            std::memcpy(self.px, px, sizeof px);
            recs.push_back(self);
        }
        ActEnv env = ownEnv(s, cur);
        // The new body's sight rides in this frame when it differs from what the client holds.
        const bool withSight = env.sight <= 0xff && (!s.sentVision.sightKnown || s.sentVision.sight != env.sight);
        if (withSight) s.sentVision.sightKnown = true, s.sentVision.sight = env.sight;
        const ViewEnt* named = nullptr;
        const EyeSel sel = eyeSel(s, sp, named);
        sendFrame(s, ft::WorldState,
                  eyeBundleBody(env, false, true, true, x, eyeX, y, eyeY, sp.x, sp.y, std::move(gone), std::move(recs),
                                withSight, sel));
        int mx = std::max(int(dmb_->grid.maxX), 1), my = std::max(int(dmb_->grid.maxY), 1);
        uint32_t turfAppid = 0;
        if (s.win.set) {
            size_t at = size_t(y - 1 - s.win.y0) * size_t(s.win.sx) + size_t(x - 1 - s.win.x0);
            if (x - 1 >= s.win.x0 && y - 1 >= s.win.y0 && x - 1 < s.win.x0 + s.win.sx && at < s.winCells.size())
                turfAppid = s.winCells[at];
        }
        if (sp.cont && named) {
            // A body inside a container is bound as an unplaced one, with the container's id, key and look after it.
            sendMobBind(s, containerMobBind6A(cow, ref, netid, named->slot, named->ref, named->appid));
        } else {
            sendMobBind(s, mobBindingBody(mx, my, cow, ref, netid, x, y, int(wz) + 1, turfAppid));
        }
    } else {
        // A body on no turf sees nothing: the client's mobs are cleared and the first turf it is put on rebuilds them.
        clearView(s, true);
        sendMobBind(s, unplacedBind6A(cow, ref, netid));
    }

    s.ms.bound = s.ms.wireAppid = cow;
    s.ms.mob26 = body;
    s.ms.lastDir = dir;
    s.ms.mobX = onTurf ? x : 0, s.ms.mobY = onTurf ? y : 0, s.ms.mobZ = onTurf ? z : 0;
    s.ms.eyeX = eyeX, s.ms.eyeY = eyeY;
    s.ms.eyeTX = onTurf ? sp.x : 1, s.ms.eyeTY = onTurf ? sp.y : 1;
    s.ms.live = onTurf, s.ms.cont = sp.cont, s.ms.selfHeld = onTurf && !sp.cont;
    s.ms.eyeKind = onTurf ? sp.kind : 1, s.ms.eyeType = onTurf ? sp.type : 0;
    s.ms.eyeKey = onTurf && sp.atom.isHeap() ? sp.atom.ptr() : nullptr;
    s.ms.eyeContainer = onTurf && sp.container;
    s.ownNoTurf = !onTurf;
    s.ownSeeded = true;
    s.lastOwnIcon = ownIconKey(cur);
    s.lastOwnOvSig = poseNow(cur).ov;
    s.lastOwnPose = 0;
    s.lastOwnSig = atomSig(cur, false), s.lastOwnDir = dirSig(cur.datum());
    readPixels(cur, s.lastOwnPx);
    log("session " + s.ckey + " moved to a new mob " + in.prog.types[ca->vmFlags]->path + " at (" + std::to_string(x) +
        "," + std::to_string(y) + "," + std::to_string(z) + ")");
    return true;
}

// What an eye at (x, y, cz) changes in the mobs the client holds: those outside the mob window (or gone) are
// dropped into `gone`, those inside it that the client lacks are introduced into `recs`. `reset` forgets every mob
// without a retraction first, for a client whose view was cleared. The player's own body is never listed.
void Game::eyeJump(Session& s, int x, int y, int cz, bool reset, std::vector<std::pair<uint32_t, uint16_t>>& gone,
                   std::vector<EyeMobRec>& recs) {
    vm::Interp& in = *interp_;
    int x0, y0, x1, y1;
    mobWindow(s, x, y, x0, y0, x1, y1);
    nameTurfs(s, x, y, cz);
    for (const ViewEnt& e : s.view)
        if (e.holds || !e.vis.empty()) nameFrom(in.atomOf(e.obj));
    for (size_t i = 0; i < named_.cells.size(); i++) nameFrom(turfOfCell(named_.cells[i]));
    std::set<const void*> held;
    size_t kept = 0;
    for (size_t i = 0; i < s.view.size(); i++) {
        ViewEnt& e = s.view[i];
        if (e.isMob) {
            Atom* a = in.atomOf(e.obj);
            int ax = 0, ay = 0, az = 0;
            bool inside = false;
            if (a && !a->deleted() && !reset) {
                in.coordsOf(a, ax, ay, az);
                inside = ax >= x0 && ax <= x1 && ay >= y0 && ay <= y1 && az == cz;
                if (!inside && ax >= 1 && !named_.cells.empty())
                    inside = named_.known.count(uint32_t(((az - 1) * in.maxY() + ay - 1) * in.maxX() + ax - 1)) != 0;
            }
            if (!inside) {
                if (!reset) gone.push_back({e.slot, e.ref});
                continue;
            }
            held.insert(e.obj.ptr());
        }
        if (kept != i) s.view[kept] = std::move(e);
        kept++;
    }
    s.view.erase(s.view.begin() + long(kept), s.view.end());
    for (const Value& v : viewSet(s, x, y, cz, in.atomOf(s.mob)))
        if (in.atomKindOf(in.atomOf(v)) == 4 && !held.count(v.ptr())) recs.push_back(introduceMob(s, v));
}

// Retracts a mob from the session's view.
void Game::leaveMob(Session& s, const ViewEnt& e) { s.mobTick.gone.push_back({e.slot, e.ref}); }

// What the tick changed in the client's mobs goes out as one frame.
void Game::sendMobTick(Session& s) {
    if (s.mobTick.empty()) return;
    for (const Bytes& b : mobTickBodies(std::exchange(s.mobTick, {}))) sendFrame(s, ft::WorldState, b);
}

// The pose of a tracked atom against what the client last heard.
void Game::remember(ViewEnt& e) {
    const Pose p = poseNow(e.obj);
    std::memcpy(e.px, p.px, sizeof e.px);
    e.sig = p.sig, e.ovSig = p.ov, e.icon = p.icon, e.holds = p.holds;
    e.poseAt = p.stamp, e.sigAt = p.entry, e.sigGen = sigGen_;
}

void Game::poseUpdate(Session& s, ViewEnt& e, int x, int y, int z) {
    const bool pos = x != e.x || y != e.y || z != e.z;
    if (!pos && e.poseAt && e.sigGen == sigGen_ && !sigVerifying()) {
        const auto* at = static_cast<const SigEntry*>(e.sigAt);
        if (at->pose == e.poseAt && sigStands(*at)) return;
    }
    const Pose now = poseNow(e.obj);
    const bool turned = now.dir != e.dir, resprited = e.isMob && now.icon != e.icon, redressed = now.ov != e.ovSig;
    const bool restyled = now.sig != e.sig;
    const bool moved = std::memcmp(now.px, e.px, sizeof e.px) != 0;
    std::memcpy(e.px, now.px, sizeof e.px);
    e.sig = now.sig, e.ovSig = now.ov, e.icon = now.icon, e.holds = now.holds;
    e.poseAt = now.stamp, e.sigAt = now.entry, e.sigGen = sigGen_;
    if (!pos && !turned && !resprited && !redressed && !restyled && !moved) return;
    const uint8_t dir = now.dir;
    const int16_t* pxp = moved ? e.px : nullptr;
    if (!e.isMob && !turned && !redressed && !restyled) {
        e.x = x, e.y = y, e.z = z;
        sendFrame(s, ft::InView, inView08Update(e.slot, e.ref, pos, x, y, z, false, dir, false, 0, pxp));
        return;
    }
    e.x = x, e.y = y, e.z = z, e.dir = dir;
    MobTick::Rec m{e.slot, e.ref, pos, turned, false, moved, x, y, z, dir, 0, {}};
    std::memcpy(m.px, e.px, sizeof m.px);
    if (e.isMob && !turned && !resprited && !redressed && !restyled) {
        s.mobTick.recs.push_back(m);
        return;
    }
    // A new pose takes the appearance for it, shared by content like the player's own.
    const Look& look = lookOf(e.obj, kLookAtom);
    const uint32_t appid = look.appid;
    sendMissing(s, look);
    bool appr = appid != e.appid;
    e.appid = appid;
    if (e.isMob) {
        m.dressed = appr, m.appid = appid;
        if (pos || turned || appr || moved) s.mobTick.recs.push_back(m);
        return;
    }
    sendFrame(s, ft::InView, inView08Update(e.slot, e.ref, pos, x, y, z, turned, dir, appr, appid, pxp));
}

// The tick length and the client's frame length, in ms, as the world has them now. A client with no fps of its own
// draws a frame per tick.
std::pair<int, int> Game::metricNow(const Session& s) {
    const int tick = tickLagMs();
    int frame = tick;
    if (s.client.isHeap()) {
        Value f = varOfText(s.client, "fps");
        if (f.isNumber() && f.num() > 0) frame = std::max(1, int(std::lround(1000.0 / f.num())));
    }
    return {tick, frame};
}

// The client is told again when the tick or its frame length changed (world.tick_lag, client.fps).
void Game::metricDiff(Session& s) {
    if (s.sentMetric.tick < 0 || s.phase != Session::Phase::Live) return;
    const auto [tick, frame] = metricNow(s);
    if (tick == s.sentMetric.tick && frame == s.sentMetric.frame) return;
    s.sentMetric.tick = tick, s.sentMetric.frame = frame;
    Bytes b;
    put32(b, uint32_t(tick));
    put32(b, uint32_t(frame));
    sendFrame(s, ft::Metric, b);
}

void Game::viewDiff(Session& s) {
    metricDiff(s);
    vm::Interp& in = *interp_;
    Atom* mob = in.atomOf(s.mob);
    if (!mob) return;
    const EyeSpot sp = eyeSpot(s);
    const bool onTurf = sp.turf;
    const int x = sp.mapX, y = sp.mapY, z = sp.mapZ;  // where the body stands
    const int ez = sp.z;                              // the level the eye is on
    const void* eyeKey = sp.atom.isHeap() ? sp.atom.ptr() : nullptr;
    // The view walk: membership and poses, in the order it meets the atoms. `objsOnly` leaves the mobs to the pass
    // after the eye frame, which orders the objs before it.
    auto walk = [&](bool objsOnly) {
        // Membership and poses, in the order the view walk meets the atoms.
        std::vector<Placed>& cur = placed_;
        cur.clear();
        tilesSync();
        Session::Walk now;
        now.stands = onTurf && !objsOnly && onLevel(ez);
        now.mob = mob, now.z = onTurf ? ez : 0;
        now.map = tilesGen_, now.at = tileClock_, now.dirAt = dirSideGen_, now.mint = mint_.size();
        mobWindow(s, s.ms.eyeX, s.ms.eyeY, now.x0, now.y0, now.x1, now.y1);
        nameTurfs(s, s.ms.eyeX, s.ms.eyeY, now.z, true);
        now.stands = now.stands && named_.cells.empty();
        const Session::Walk was = std::exchange(s.walk, Session::Walk{});
        // The same view as last time, with nothing named outside it.
        bool still = now.stands && was.stands && was.sameEye(now) && was.dirAt == now.dirAt;
        if (still && was.holds) {
            for (const ViewEnt& e : s.view)
                if (e.holds) nameFrom(in.atomOf(e.obj));
            now.stands = still = named_.cells.empty();
            if (!still) nameTurfs(s, s.ms.eyeX, s.ms.eyeY, now.z, true);
        }
        const int row = now.x1 - now.x0 + 1;
        const auto cellAt = [&](int cx, int cy) {
            return uint32_t(((ez - 1) * in.maxY() + cy - 1) * in.maxX() + cx - 1);
        };
        const auto dirtyAt = [&](int cx, int cy) -> uint8_t& {
            return dirty_[size_t(cy - now.y0) * size_t(row) + size_t(cx - now.x0)];
        };
        const bool verify = still && sigVerifying();  // looks at all, and says so where that made a difference
        bool any = false;
        if (now.stands) {
            dirty_.assign(size_t(row) * size_t(now.y1 - now.y0 + 1), !still);
            for (int cy = now.y0; cy <= now.y1; cy++)
                for (int cx = now.x0; cx <= now.x1; cx++) {
                    const uint32_t c = cellAt(cx, cy);
                    const TileMark& m = tiles_[c];
                    const bool dirty = !still || m.changed > was.at || (m.mint && was.mint != now.mint);
                    if (!dirty && !verify) continue;
                    if (dirty) any = true, dirtyAt(cx, cy) = 1, tileWatch(c);
                    if (Atom* t = in.gridAt(c); t && t->contents.isList()) placedOn(t, cx, cy, ez, mob, cur);
                }
        } else if (onTurf) {
            placedAround(s, s.ms.eyeX, s.ms.eyeY, ez, mob, cur);
        }
        now.holds = still && was.holds;
        const size_t inView = cur.size();
        const uint64_t walkNo = ++walkNo_;
        const size_t firstNew = s.view.size();
        size_t met = 0, at = 0, cell = 0;
        // What is met can name more turfs, whose things are met after it.
        do {
            for (; cell < named_.cells.size(); cell++) {
                Atom* t = turfOfCell(named_.cells[cell]);
                if (!t) continue;
                nameFrom(t);
                if (!t->contents.isList()) continue;
                int cx = 0, cy = 0, lz = 0;
                in.coordsOf(t, cx, cy, lz);
                for (const Value& v : *t->contents.list()) {
                    Atom* a = in.atomOf(v);
                    if (!a || a->loc != t || a == mob || a->deleted()) continue;
                    const int k = in.atomKindOf(a);
                    if (k == 3 || k == 4) cur.push_back({a, cx, cy, k == 4, lz});
                }
            }
            for (; at < cur.size(); at++) {
                const Placed& p = cur[at];
                const size_t told = s.held.size() + s.mobTick.recs.size();
                ViewEnt* e = s.view.find(p.atom, [&](const ViewEnt& ent) { return ent.obj.ptr() == p.atom; });
                if (e) {
                    if (e->met != walkNo) met++;
                    e->met = walkNo;
                    if (!objsOnly || !e->isMob) poseUpdate(s, *e, p.x, p.y, p.z);
                } else if (p.mob) {
                    if (objsOnly) continue;
                    enterMob(s, Value::of(p.atom)), met++;
                } else {
                    enterObj(s, Value::of(p.atom)), met++;
                }
                const ViewEnt& v = e ? *e : s.view.back();
                const size_t named = named_.cells.size();
                if (v.holds) now.holds = true, nameFrom(p.atom);
                if (!now.stands || at >= inView) continue;
                tileThing(cellAt(p.x, p.y), v.poseAt ? static_cast<const SigEntry*>(v.sigAt) : nullptr);
                if (verify && !dirtyAt(p.x, p.y) &&
                    (!e || named != named_.cells.size() || told != s.held.size() + s.mobTick.recs.size()))
                    sigMismatch("view", Value::of(p.atom));
            }
        } while (cell < named_.cells.size());
        if (firstNew < s.view.size()) sendNewObjects(s, firstNew);
        now.stands = now.stands && named_.cells.empty();
        s.walk = now;
        if (met == s.view.size() || (still && !verify && !any)) return;
        s.walk.holds = false;
        // In the same view only what stood on a tile that changed can have left.
        const auto stays = [&](const ViewEnt& e) {
            if (e.met == walkNo) return true;
            if (!still) return false;
            const bool inside = e.x >= now.x0 && e.x <= now.x1 && e.y >= now.y0 && e.y <= now.y1;
            if (!inside || dirtyAt(e.x, e.y)) return false;
            if (verify) sigMismatch("view", e.obj);
            return !verify;
        };
        // Tracked atoms the walk did not meet: one that left or died is retracted.
        // Retired entries are dropped in one pass: erasing them one at a time from a view the burst filled with the
        // whole map is quadratic.
        size_t kept = 0;
        for (size_t i = 0; i < s.view.size(); i++) {
            ViewEnt& e = s.view[i];
            if ((e.isMob && objsOnly) || stays(e)) {
                s.walk.holds |= e.holds;
                if (kept != i) s.view[kept] = std::move(e);
                kept++;
            } else if (e.isMob) {
                leaveMob(s, e);
            } else {
                Atom* a = in.atomOf(e.obj);
                const bool gone = !a || a->deleted();
                // An obj put inside another atom is sent off the map, and one on the client's screen to wherever it is
                // now; one that left the window or died is torn down.
                int ox = 0, oy = 0, oz = 0;
                const bool shown =
                    !gone && s.screen.find(e.obj.ptr(), [&](const auto& on) { return on.slot == e.slot; });
                if (shown) in.coordsOf(a, ox, oy, oz);
                if (ox >= 1)
                    sendFrame(s, ft::InView,
                              inView08Update(e.slot, e.ref, true, ox, oy, oz, false, 0, false, 0, nullptr));
                else if (shown || (!gone && a->loc && in.atomKindOf(a->loc) >= 3))
                    sendFrame(s, ft::InView, inView08Off(e.slot, e.ref));
                else
                    sendFrame(s, ft::InView, inView08Delta(e.slot, e.ref));
            }
        }
        if (kept < s.view.size()) s.view.erase(s.view.begin() + long(kept), s.view.end());
    };
    if (!onTurf && s.ms.live) {
        // The eye reached no turf (the body went to null, or into a container that is in null): the client's view is
        // emptied. A body that leaves a turf for no container at all is also told so by a 7-byte 0x006a.
        clearView(s, true);
        if (!s.ms.cont && !sp.cont) sendFrame(s, ft::StatBind, offMapBind6A());
        s.ms.live = false, s.ms.cont = sp.cont, s.ms.selfHeld = false;
        s.ms.mobX = s.ms.mobY = s.ms.mobZ = 0;
        s.ms.eyeKind = 1, s.ms.eyeType = 0, s.ms.eyeKey = nullptr, s.ms.eyeContainer = false;
        s.ownNoTurf = true;
    }
    // The eye is put on a turf after the client's view was cleared (everything is announced again), or moves: the
    // body was moved by something other than the client (a DM step, a teleport), it went into or out of a container,
    // the container was carried, or client.eye changed. Each is one eye frame with the view's changes in it; a body
    // that stands on a turf also gets the 15-byte 0x006a naming it, one that went into a container the 17-byte one
    // naming the container. The view below is judged from the new eye.
    int eyeX = 1, eyeY = 1;
    if (onTurf) eyeFor(s, sp.x, sp.y, eyeX, eyeY);
    bool selfHeldNow = false;
    if (onTurf && sp.mapValid && !sp.cont) {
        int wx0, wy0, wx1, wy1;
        mobWindow(s, eyeX, eyeY, wx0, wy0, wx1, wy1);
        selfHeldNow = x >= wx0 && x <= wx1 && y >= wy0 && y <= wy1 && z == ez;
    }
    const bool identity = onTurf && (sp.kind != s.ms.eyeKind || sp.type != s.ms.eyeType || eyeKey != s.ms.eyeKey ||
                                     sp.container != s.ms.eyeContainer || sp.cont != s.ms.cont);
    const bool placed = onTurf && s.ownNoTurf;
    const bool moved = onTurf && !placed &&
                       (x != s.ms.mobX || y != s.ms.mobY || z != s.ms.mobZ || sp.x != s.ms.eyeTX ||
                        sp.y != s.ms.eyeTY || identity || selfHeldNow != s.ms.selfHeld);
    if (placed || moved) {
        // A change of level alone carries no eye block and no 0x006a: the level rides in the mob records.
        const bool mapDx = placed || x != s.ms.mobX, mapDy = placed || y != s.ms.mobY;
        const bool mapMoved = mapDx || mapDy || z != s.ms.mobZ;
        const bool dx = mapDx || identity || sp.x != s.ms.eyeTX, dy = mapDy || identity || sp.y != s.ms.eyeTY;
        const bool wasCont = s.ms.cont, wasHeld = s.ms.selfHeld;
        s.ownNoTurf = false;
        if (placed) {  // the rebuilt view carries the sight as a byte
            ActEnv env;
            fillVision(s.mob, env);
            s.sentVision.sightKnown = env.sight <= 0xff, s.sentVision.sight = env.sight;
        }
        s.ms.mobX = x, s.ms.mobY = y, s.ms.mobZ = z;
        s.ms.eyeTX = sp.x, s.ms.eyeTY = sp.y;
        s.ms.eyeX = eyeX, s.ms.eyeY = eyeY;
        s.ms.live = true, s.ms.cont = sp.cont, s.ms.selfHeld = selfHeldNow;
        s.ms.eyeKind = sp.kind, s.ms.eyeType = sp.type, s.ms.eyeKey = eyeKey, s.ms.eyeContainer = sp.container;
        slideWindow(s, eyeX, eyeY, ez);
        walk(true);
        std::vector<std::pair<uint32_t, uint16_t>> gone;
        std::vector<EyeMobRec> recs;
        eyeJump(s, eyeX, eyeY, ez, placed, gone, recs);
        if (wasHeld && !selfHeldNow && !placed) gone.push_back({uint32_t(s.ms.selfRef), s.ms.selfNetid});
        if (selfHeldNow && (mapMoved || placed || !wasHeld)) {
            EyeMobRec self;
            self.id = uint32_t(s.ms.selfRef), self.netid = s.ms.selfNetid, self.x = x, self.y = y, self.z = z;
            if (placed || !wasHeld) {
                self.dir = dirOf(s.mob), self.appid = s.ms.bound, self.dirAppr = self.pixel = true;
                s.ms.lastDir = self.dir;  // the record carries the facing: ownRemint must not send it again
                readPixels(s.mob, self.px);
            }
            recs.push_back(self);
        }
        // The mob the eye follows: where it moved rides in the eye frame.
        if (sp.type == 3) {
            for (ViewEnt& e : s.view) {
                if (!e.isMob || !e.obj.identical(sp.atom)) continue;
                bool listed = false;
                for (const EyeMobRec& r : recs) listed = listed || r.id == e.slot;
                int ax = 0, ay = 0, az = 0;
                in.coordsOf(in.atomOf(e.obj), ax, ay, az);
                if (!listed && ax >= 1 && (ax != e.x || ay != e.y || az != e.z)) {
                    EyeMobRec r;
                    r.id = e.slot, r.netid = e.ref, r.x = ax, r.y = ay, r.z = az;
                    recs.push_back(r);
                    e.x = ax, e.y = ay, e.z = az;
                }
            }
        }
        const ViewEnt* named = nullptr;
        const EyeSel sel = eyeSel(s, sp, named);
        sendFrame(s, ft::WorldState,
                  eyeBundleBody(ownEnv(s, s.mob), placed, dx, dy, x, eyeX, y, eyeY, sp.x, sp.y, std::move(gone),
                                std::move(recs), false, sel));
        if (sp.cont && !wasCont && named)
            sendFrame(s, ft::StatBind, containerBind6A(named->slot, named->ref, named->appid));
        if (!sp.cont && (mapDx || mapDy || wasCont)) sendFrame(s, ft::StatBind, moveAck6A(x, y, dmb_->grid.maxX));
    }

    visionDiff(s);

    // A client.view that changed is told at once, not at the next step.
    slideWindow(s, s.ms.eyeX, s.ms.eyeY, s.win.z);

    walk(false);

    if (onTurf) {
        auditView(s);
        ownRemint(s);
    }
    sendMobTick(s);
}

// WITHIN_VIEW_AUDIT=1: after the view is brought up to date, every tracked atom's appearance is built afresh and
// compared with the content its appid names. A difference is an atom the client is shown with an out-of-date look; it
// is logged once when it starts and once when it resolves (how many ticks it lasted).
void Game::auditView(Session& s) {
    if (audit_ < 0) {
        const char* v = devEnv("WITHIN_VIEW_AUDIT");
        audit_ = v && std::strcmp(v, "1") == 0;
    }
    if (audit_ != 1) return;
    vm::Interp& in = *interp_;
    OvSink quiet = [this](const Bytes& body) { return appr_.alloc(Bytes(body.begin() + 4, body.end())); };
    std::map<uint32_t, int> bySlotObj, bySlotMob;
    for (ViewEnt& e : s.view) {
        Atom* a = in.atomOf(e.obj);
        if (!a || a->deleted()) {
            auditCount_[1]++;
            if (auditCount_[1] <= 200)
                log("AUDIT deleted-in-view slot " + std::to_string(e.slot) + " tick " + std::to_string(tick_));
            continue;
        }
        if ((e.isMob ? bySlotMob : bySlotObj)[e.slot]++ == 1) {
            auditCount_[2]++;
            if (auditCount_[2] <= 200)
                log(std::string("AUDIT duplicate-slot ") + (e.isMob ? "mob " : "obj ") + std::to_string(e.slot) + " " +
                    in.typePath(e.obj) + " tick " + std::to_string(tick_));
        }
        int x = 0, y = 0, z = 0;
        in.coordsOf(a, x, y, z);
        if (x < 1) continue;  // off the map (in a container): its record keeps the last look
        std::string path = in.prog.types[a->vmFlags]->path;
        Bytes body = movableFlyweight(0, path, e.isMob, e.obj, &quiet);
        Bytes fresh(body.begin() + 4, body.end());
        const Bytes* held = appr_.contentOf(e.appid);
        bool same = held && *held == fresh;
        if (same) {
            if (e.staleSince) {
                log("AUDIT resolved " + path + " slot " + std::to_string(e.slot) + " after " +
                    std::to_string(tick_ - long(e.staleSince)) + " ticks");
                e.staleSince = 0;
            }
            continue;
        }
        if (e.staleSince) continue;
        e.staleSince = tick_ ? uint64_t(tick_) : 1;
        auditCount_[0]++;
        size_t off = 0;
        if (held)
            while (off < held->size() && off < fresh.size() && (*held)[off] == fresh[off]) off++;
        if (auditCount_[0] <= 3000)
            log(std::string("AUDIT stale-appearance ") + (e.isMob ? "mob " : "obj ") + path + " slot " +
                std::to_string(e.slot) + " appid " + std::to_string(e.appid) + " first-diff-offset " +
                std::to_string(off) + (held ? "" : " (id has no content)") + " tick " + std::to_string(tick_));
    }
}

}  // namespace within::game
