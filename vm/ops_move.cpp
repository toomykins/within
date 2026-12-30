// step, step_to/away/towards/rand, get_step_to/away/rand and the walk family: single steps through the atom's own
// Move(), an obstacle-avoiding search for the "to" forms, and the repeating movers walk*() install.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <queue>
#include <unordered_map>

#include "opcodes.h"
#include "ops.h"

namespace within::vm {

namespace {

constexpr int N = 1, S = 2, E = 4, W = 8, UP = 16, DOWN = 32;
constexpr int kRing[8] = {N, N | E, E, S | E, S, S | W, W, N | W};

int ringIndex(int dir) {
    for (int i = 0; i < 8; ++i)
        if (kRing[i] == dir) return i;
    return -1;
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

Atom* turfOf(Atom* a) {
    for (int guard = 0; a && guard < 64; ++guard, a = a->loc)
        if (a->tag() == Tag::Turf) return a;
    return nullptr;
}

bool xyz(Interp& in, Atom* a, int& x, int& y, int& z) {
    Atom* t = a ? turfOf(a) : nullptr;
    if (!t) return false;
    in.coordsOf(t, x, y, z);
    return true;
}

bool movable(Interp& in, Atom* a) { return a && in.prog.types[a->vmFlags]->movable; }

bool dense(Interp& in, Atom* a) {
    uint16_t s = a->type()->slotOf(in.prog.nm.density);
    return s != ObjType::kNoSlot && truthy(a->get(s));
}

int dirOf(Interp& in, Atom* a) {
    uint16_t s = a->type()->slotOf(in.prog.nm.dir);
    if (s == ObjType::kNoSlot) return 0;
    const Value& v = a->get(s);
    return v.isNumber() ? int(v.num()) : 0;
}

// get_step(Ref, Dir): the turf one tile along dir from Ref's turf, or null off the map.
Atom* stepTurf(Interp& in, Atom* ref, int dir) {
    int x, y, z;
    if (!xyz(in, ref, x, y, z)) return nullptr;
    int dx, dy;
    dirDelta(dir, dx, dy);
    return in.turfAt(x + dx, y + dy, z + ((dir & UP) ? 1 : (dir & DOWN) ? -1 : 0));
}

int getDir(Interp& in, Atom* a, Atom* b) {
    int ax, ay, az, bx, by, bz;
    if (!xyz(in, a, ax, ay, az) || !xyz(in, b, bx, by, bz)) return 0;
    return dirBetween(ax, ay, bx, by);
}

// get_dist: Chebyshev, -1 for the same atom, +inf when either has no tile.
double getDist(Interp& in, Atom* a, Atom* b) {
    if (a && a == b) return -1;
    int ax, ay, az, bx, by, bz;
    if (!xyz(in, a, ax, ay, az) || !xyz(in, b, bx, by, bz)) return INFINITY;
    return std::max(std::abs(bx - ax), std::abs(by - ay));
}

// The atom's own Move() when the world declares one, else the native move.
bool callMove(Interp& in, Atom* a, std::vector<Value> args) {
    if (!movable(in, a)) return false;
    Value keep = Value::of(a);
    const Value nobody;
    const Interp::UsrScope who(in, nobody);
    if (const DmString* nm = in.heap.strings().find("Move")) {
        if (ProcInfo* p = in.prog.findProc(int(a->vmFlags), nm))
            return truthy(in.callFromNative(p, keep, std::move(args), a->tag() == Tag::Mob ? keep : Value()));
        Frame none;
        Value out;
        in.atomNative(none, a, nm, args, out);
        return truthy(out);
    }
    return truthy(in.moveAtom(a, in.atomOf(args[0]), toI32(numOf(args[1]))));
}

// Moves by pixels: its step_size or its box is not a tile, or it stands off the corner of one.
bool movesByPixel(Interp& in, Atom* a) {
    const uint16_t s = in.boxSlots().stepSize;
    if (!a->loc || a->loc->tag() != Tag::Turf) return false;
    return !in.fillsTile(a) || (s != ObjType::kNoSlot && numOf(a->peek(s)) != float(in.iconSize()));
}

// One step towards `dest`, a turf next to it. A speed counts only for what moves by pixels.
bool moveDM(Interp& in, Atom* a, Atom* dest, int dir, float speed) {
    if (!movable(in, a)) return false;
    if (int dx, dy; movesByPixel(in, a)) {
        const Interp::BoxSlots& s = in.boxSlots();
        float by = speed > 0 ? speed : numOf(a->peek(s.stepSize));
        if (const float sz = float(in.iconSize()); in.movesByTile(a)) by = std::max(1.0f, std::floor(by / sz)) * sz;
        dirDelta(dir, dx, dy);
        return callMove(
            in, a,
            {Value::of(a->loc), Value::number(float(dir)), Value::number(numOf(a->peek(s.stepX)) + float(dx) * by),
             Value::number(numOf(a->peek(s.stepY)) + float(dy) * by)});
    }
    return callMove(in, a, {dest ? Value::of(dest) : Value(), Value::number(float(dir)), Value(), Value()});
}

bool stepDir(Interp& in, Atom* a, int dir, float speed) {
    if (!a || !dir) return false;  // no heading: no Move() either
    Atom* t = stepTurf(in, a, dir);
    return (t || (movable(in, a) && movesByPixel(in, a))) && moveDM(in, a, t, dir, speed);
}

// ---- get_step_towards / away / rand --------------------------------------------------------------

Atom* getStepTowards(Interp& in, Atom* ref, Atom* trg) {
    if (!ref || !trg) return nullptr;
    return stepTurf(in, ref, getDir(in, ref, trg));
}

int viewRadius(Interp& in) {
    Value v = in.worldVar(in.prog.nm.view);
    if (v.isNumber()) return v.num() > 0 ? int(v.num()) : 0;
    if (v.isString()) {
        std::string s(v.str()->view());
        size_t i = s.find_first_of("xX");
        if (i != std::string::npos && i > 0 && i + 1 < s.size()) {
            int w = std::atoi(s.substr(0, i).c_str()), h = std::atoi(s.substr(i + 1).c_str());
            if (w > 0 && h > 0) return (w - 1) / 2;
        }
    }
    return 0;
}

Atom* getStepAway(Interp& in, Atom* ref, Atom* trg, int max) {
    if (!ref || !trg) return nullptr;
    if (max <= 0) max = viewRadius(in) + 1;
    if (getDist(in, ref, trg) > double(max)) return nullptr;
    int toward = getDir(in, ref, trg);
    if (toward == 0) return stepTurf(in, ref, kRing[in.randomWord() % 8]);
    int opp = 0;
    if (toward & N) opp |= S;
    if (toward & S) opp |= N;
    if (toward & E) opp |= W;
    if (toward & W) opp |= E;
    if (Atom* t = stepTurf(in, ref, opp)) return t;
    // The away-step leaves the map: a random on-map cardinal that is not straight at the target.
    std::vector<Atom*> cands;
    for (int c : {N, E, S, W}) {
        if (c == toward) continue;
        if (Atom* t = stepTurf(in, ref, c)) cands.push_back(t);
    }
    if (cands.empty()) return nullptr;
    return cands[in.randomWord() % cands.size()];
}

bool pathPassable(Interp& in, Atom* loc, Atom* mover, Atom* trg, bool isGoal);

// get_step_rand(Ref): walks the steps that can be taken, nearest to Ref.dir first, taking each with probability 7/8;
// the step straight back is taken with 1/8; null when none is taken.
Atom* getStepRand(Interp& in, Atom* ref) {
    if (!ref) return nullptr;
    int idx = movable(in, ref) ? ringIndex(dirOf(in, ref)) : -1;
    if (idx < 0) return stepTurf(in, ref, kRing[in.randomWord() % 8]);
    std::vector<std::pair<int, Atom*>> byDist[5];  // angular distance in 45 degree steps -> its steps
    for (int k = 0; k < 8; ++k) {
        Atom* t = stepTurf(in, ref, kRing[k]);
        if (!t || !pathPassable(in, t, ref, nullptr, false)) continue;
        int d = std::abs(k - idx);
        byDist[std::min(d, 8 - d)].push_back({k, t});
    }
    for (auto& group : byDist) {
        for (size_t i = group.size(); i > 1; --i)
            std::swap(group[i - 1], group[in.randomWord() % i]);  // ties in any order
        for (const auto& [k, t] : group) {
            int d = std::abs(k - idx);
            double accept = std::min(d, 8 - d) == 4 ? 0.125 : 0.875;
            if (double(in.randomFloat().num()) < accept) return t;
        }
    }
    return nullptr;
}

// ---- the search behind get_step_to, step_to and walk_to ---------------------------------------------

constexpr int kPathNodeCap = 800;
constexpr int kPathAllowanceFloor = 24;

int pathMaxCost(int d) { return d + std::max(d + 4, kPathAllowanceFloor); }

bool pathPassable(Interp& in, Atom* loc, Atom* mover, Atom* trg, bool isGoal) {
    if (!dense(in, mover)) return true;  // only a dense mover is stopped by density
    if (dense(in, loc)) return false;
    if (List* c = in.contentsOf(loc, false))
        for (const Value& v : *c) {
            Atom* o = in.atomOf(v);
            if (!o || o == mover || (isGoal && o == trg)) continue;
            if (dense(in, o)) return false;
        }
    return true;
}

struct PathNode {
    Atom* turf;
    int g, f;
    int rec;  // index into the search's records: the parent chain is the path
    int seq;
};
struct PathLater {
    bool operator()(const PathNode& a, const PathNode& b) const {
        if (a.f != b.f) return a.f > b.f;
        if (a.g != b.g) return a.g < b.g;
        return a.seq > b.seq;
    }
};
struct PathRec {
    Atom* turf;
    int parent;
};

int cheby(int ax, int ay, int bx, int by) { return std::max(std::abs(bx - ax), std::abs(by - ay)); }

// The turfs of a path from the first step to the one within min of the goal; empty when none is found.
// With partial, a search that never gets within min answers the way toward the explored turf nearest the goal.
std::vector<Atom*> pathSearch(Interp& in, Atom* mover, Atom* trg, Atom* start, Atom* goal, int min, int d,
                              bool partial = false) {
    int sx, sy, sz, gx, gy, gz;
    in.coordsOf(start, sx, sy, sz);
    in.coordsOf(goal, gx, gy, gz);
    if (gz != sz) return {};
    const int maxCost = pathMaxCost(d);
    int seq = 0, expanded = 0;
    std::vector<PathRec> recs{{start, -1}};
    int nearRec = 0, nearH = cheby(sx, sy, gx, gy);
    auto chain = [&](int rec) {
        std::vector<Atom*> path;
        for (int r = rec; r > 0; r = recs[size_t(r)].parent) path.push_back(recs[size_t(r)].turf);
        std::reverse(path.begin(), path.end());
        return path;
    };
    std::priority_queue<PathNode, std::vector<PathNode>, PathLater> open;
    std::unordered_map<Atom*, int> best{{start, 0}};
    open.push({start, 0, cheby(sx, sy, gx, gy), 0, 0});
    while (!open.empty()) {
        PathNode cur = open.top();
        open.pop();
        if (auto it = best.find(cur.turf); it != best.end() && it->second < cur.g) continue;
        int cx, cy, cz;
        in.coordsOf(cur.turf, cx, cy, cz);
        if (cur.rec != 0 && cheby(cx, cy, gx, gy) <= min) return chain(cur.rec);
        if (int h = cheby(cx, cy, gx, gy); h < nearH) nearH = h, nearRec = cur.rec;
        if (++expanded > kPathNodeCap) return partial ? chain(nearRec) : std::vector<Atom*>{};
        int ti = ringIndex(dirBetween(cx, cy, gx, gy));
        static const int kFan[8] = {0, 1, -1, 2, -2, 3, -3, 4};
        for (int k = 0; k < 8; ++k) {
            int dir = ti < 0 ? kRing[k] : kRing[((ti + kFan[k]) % 8 + 8) % 8];
            int dx, dy;
            dirDelta(dir, dx, dy);
            Atom* nt = in.turfAt(cx + dx, cy + dy, sz);
            if (!nt) continue;
            int ng = cur.g + 1;
            if (ng > maxCost) continue;
            if (auto it = best.find(nt); it != best.end() && it->second <= ng) continue;
            if (!pathPassable(in, nt, mover, trg, nt == goal)) continue;
            best[nt] = ng;
            recs.push_back({nt, cur.rec});
            open.push({nt, ng, ng + cheby(cx + dx, cy + dy, gx, gy), int(recs.size()) - 1, ++seq});
        }
    }
    return partial ? chain(nearRec) : std::vector<Atom*>{};
}

Atom* pathFirstStep(Interp& in, Atom* mover, Atom* trg, Atom* start, Atom* goal, int min, int d) {
    std::vector<Atom*> p = pathSearch(in, mover, trg, start, goal, min, d);
    return p.empty() ? nullptr : p.front();
}

// get_step_to(Ref, Trg, Min): the first step of a path, null within Min, the direct step when no path is
// found, and never an impassable first step.
Atom* pathStep(Interp& in, Atom* ref, Atom* trg, int min) {
    if (!ref || !trg || !movable(in, ref)) return nullptr;
    double d = getDist(in, ref, trg);
    if (d < 0 || d <= double(min) || std::isinf(d)) return nullptr;
    Atom* start = turfOf(ref);
    Atom* goal = turfOf(trg);
    if (!start || !goal) return nullptr;
    int sx, sy, sz, gx, gy, gz;
    in.coordsOf(start, sx, sy, sz);
    in.coordsOf(goal, gx, gy, gz);
    if (sz != gz) return nullptr;
    Atom* step = pathFirstStep(in, ref, trg, start, goal, min, int(d));
    if (!step) step = getStepTowards(in, ref, trg);
    // Only a dense mover is stopped by density: a bot with density 0 is given the step onto a dense mob's or object's
    // tile, where the plain rule would have held it on the tile before.
    if (!step || (dense(in, ref) && !in.enterAllowed(step, nullptr))) return nullptr;
    return step;
}

// ---- opcodes -------------------------------------------------------------------------------------

Atom* atomArg(Interp& in, const Value& v) {
    Atom* a = in.atomOf(v);
    if (Value under; !a && v.isHeap() && isPixloc(in, v) && pixlocGet(in, v, "loc", under)) a = in.atomOf(under);
    return a;
}
Value turfv(Atom* t) { return t ? Value::of(t) : Value(); }

Status opGetStepTo(Interp& in, Frame& f, const Ins&) {
    Value lim = f.pop(), trg = f.pop(), ref = f.pop();
    f.push(turfv(pathStep(in, atomArg(in, ref), atomArg(in, trg), toI32(numOf(lim)))));
    return Status::Ok;
}
// get_steps_to(Ref, Trg, Min): the directions of the whole path get_step_to walks, in a new list.
Status opGetStepsTo(Interp& in, Frame& f, const Ins&) {
    Value lim = f.pop(), trgv = f.pop(), refv = f.pop();
    Atom* ref = atomArg(in, refv);
    Atom* trg = atomArg(in, trgv);
    int min = std::max(0, toI32(numOf(lim)));
    f.push(Value());
    if (!ref || !trg || !movable(in, ref)) return Status::Ok;
    double d = getDist(in, ref, trg);
    if (d < 0 || d <= double(min) || std::isinf(d)) return Status::Ok;
    Atom* start = turfOf(ref);
    Atom* goal = turfOf(trg);
    if (!start || !goal) return Status::Ok;
    std::vector<Atom*> path = pathSearch(in, ref, trg, start, goal, min, int(d), true);
    // The tile of a dense target is searchable but never entered by a dense mover.
    if (!path.empty() && path.back() == goal && dense(in, ref) && dense(in, trg)) path.pop_back();
    if (path.empty()) return Status::Ok;
    Value out = makeList(in);
    Atom* prev = start;
    for (Atom* t : path) {
        int ax, ay, az, bx, by, bz;
        in.coordsOf(prev, ax, ay, az);
        in.coordsOf(t, bx, by, bz);
        out.list()->append(Value::number(float(dirBetween(ax, ay, bx, by))));
        prev = t;
    }
    f.top() = out;
    return Status::Ok;
}
}  // namespace

// A /pixloc at the point of the atom's bounding box that dir names, in pixels from the map's origin (1-based); null
// for an atom that is not on a turf. A box is the tile the atom stands in, offset by step and bound; pixel_x/y do
// not move it.
Value boundPixloc(Interp& in, Atom* a, int d) {
    if (!a) return Value();
    Atom* t = a->tag() == Tag::Turf ? a : (a->loc && a->loc->tag() == Tag::Turf ? a->loc : nullptr);
    if (a->tag() == Tag::Area)
        for (uint32_t c = 0; !t && c < in.gridSize(); ++c)
            if (Atom* g = in.gridAt(c); g && g->loc == a) a = t = g;
    if (!t) return Value();
    auto num = [&](const char* n) {
        const DmString* nm = in.heap.strings().find(n);
        uint16_t sl = nm ? a->type()->slotOf(nm) : ObjType::kNoSlot;
        return sl == ObjType::kNoSlot ? 0.0 : double(numOf(a->get(sl)));
    };
    const double sz = double(in.prog.dmb.iconSize());
    int tx, ty, tz;
    in.coordsOf(t, tx, ty, tz);
    double left = (tx - 1) * sz, bottom = (ty - 1) * sz, w = sz, h = sz;
    if (a != t) {
        left += num("step_x") + num("bound_x");
        bottom += num("step_y") + num("bound_y");
        w = num("bound_width");
        h = num("bound_height");
    }
    double fx = (d & E) ? 1.0 : (d & W) ? 0.0 : 0.5;
    double fy = (d & N) ? 1.0 : (d & S) ? 0.0 : 0.5;
    return makePixloc(in, float(left + 1 + w * fx), float(bottom + 1 + h * fy), float(tz));
}

namespace {

// bound_pixloc(Atom, Dir)
Status opBoundPixloc(Interp& in, Frame& f, const Ins&) {
    Value dirv = f.pop(), av = f.pop();
    f.push(boundPixloc(in, atomArg(in, av), dirv.isNumber() ? toI32(dirv.num()) : 0));
    return Status::Ok;
}
Status opGetStepAway(Interp& in, Frame& f, const Ins&) {
    Value lim = f.pop(), trg = f.pop(), ref = f.pop();
    f.push(turfv(getStepAway(in, atomArg(in, ref), atomArg(in, trg), toI32(numOf(lim)))));
    return Status::Ok;
}
Status opGetStepRand(Interp& in, Frame& f, const Ins&) {
    Value ref = f.pop();
    f.push(turfv(getStepRand(in, atomArg(in, ref))));
    return Status::Ok;
}

// The Speed argument of the forms that have one.
template <bool Speed>
float popSpeed(Frame& f) {
    return Speed && f.sp ? numOf(f.pop()) : 0;
}

template <bool Speed>
Status opStep(Interp& in, Frame& f, const Ins&) {
    const float speed = popSpeed<Speed>(f);
    Value dir = f.pop(), ref = f.pop();
    Atom* a = atomArg(in, ref);
    f.condFlag = a && isVector(in, dir) ? callMove(in, a, {dir, Value(), Value(), Value()})
                                        : stepDir(in, a, toI32(numOf(dir)), speed);
    return Status::Ok;
}
template <bool Speed>
Status opStepTowards(Interp& in, Frame& f, const Ins&) {
    const float speed = popSpeed<Speed>(f);
    Value trg = f.pop(), ref = f.pop();
    Atom* a = atomArg(in, ref);
    f.condFlag = stepDir(in, a, getDir(in, a, atomArg(in, trg)), speed);
    return Status::Ok;
}
template <bool Speed>
Status opStepRand(Interp& in, Frame& f, const Ins&) {
    const float speed = popSpeed<Speed>(f);
    Value ref = f.pop();
    static const int dirs[4] = {N, S, E, W};
    f.condFlag = stepDir(in, atomArg(in, ref), dirs[in.randomWord() % 4], speed);
    return Status::Ok;
}
template <bool Speed>
Status opStepTo(Interp& in, Frame& f, const Ins&) {
    const float speed = popSpeed<Speed>(f);
    Value lim = f.pop(), trg = f.pop(), ref = f.pop();
    Atom* a = atomArg(in, ref);
    Atom* dest = pathStep(in, a, atomArg(in, trg), toI32(numOf(lim)));
    f.condFlag = dest && moveDM(in, a, dest, getDir(in, a, dest), speed);
    return Status::Ok;
}
template <bool Speed>
Status opStepAway(Interp& in, Frame& f, const Ins&) {
    const float speed = popSpeed<Speed>(f);
    Value lim = f.pop(), trg = f.pop(), ref = f.pop();
    Atom* a = atomArg(in, ref);
    Atom* dest = getStepAway(in, a, atomArg(in, trg), toI32(numOf(lim)));
    f.condFlag = dest && moveDM(in, a, dest, getDir(in, a, dest), speed);
    return Status::Ok;
}

template <WalkLoop::Kind K, bool Speed>
Status opWalk(Interp& in, Frame& f, const Ins&) {
    constexpr int base = K == WalkLoop::Dir       ? 3
                         : K == WalkLoop::To      ? 4
                         : K == WalkLoop::Away    ? 4
                         : K == WalkLoop::Towards ? 3
                                                  : 2;
    Value a[base + 1];
    const float speed = popSpeed<Speed>(f);
    for (int k = base; k-- > 0;) a[k] = f.pop();
    Atom* ref = atomArg(in, a[0]);
    if (!ref) return Status::Ok;
    auto lagOf = [](const Value& v) { return toI64(numOf(v)); };
    auto w = std::make_shared<WalkLoop>();
    w->ref = ref;
    w->kind = K;
    w->speed = speed;
    switch (K) {
        case WalkLoop::Dir:
            if (isVector(in, a[1])) {  // as it is now, whatever becomes of the vector
                Value x, y;
                vectorAt(in, a[1], 1, x), vectorAt(in, a[1], 2, y);
                w->byX = numOf(x), w->byY = numOf(y);
                w->byVector = true;
            }
            w->dir = toI32(numOf(a[1]));
            if (w->dir == 0 && !w->byVector) {
                in.cancelWalk(ref);
                return Status::Ok;
            }
            w->lag = lagOf(a[2]);
            break;
        case WalkLoop::To:
            w->trg = atomArg(in, a[1]);
            w->min = toI32(numOf(a[2]));
            w->lag = lagOf(a[3]);
            break;
        case WalkLoop::Away:
            w->trg = atomArg(in, a[1]);
            w->max = toI32(numOf(a[2]));
            w->lag = lagOf(a[3]);
            break;
        case WalkLoop::Towards:
            w->trg = atomArg(in, a[1]);
            w->lag = lagOf(a[2]);
            break;
        case WalkLoop::Rand: w->lag = lagOf(a[1]); break;
    }
    in.startWalk(std::move(w));
    return Status::Ok;
}

}  // namespace

// ---- walk loops -------------------------------------------------------------------------------------

void Interp::cancelWalk(Atom* ref) { walkLoops.erase(ref); }

void Interp::startWalk(std::shared_ptr<WalkLoop> w) {
    cancelWalk(w->ref);
    if (!movable(*this, w->ref)) return;
    // A target form with no target can never move, which is the same as no loop.
    if (w->kind != WalkLoop::Dir && w->kind != WalkLoop::Rand && !w->trg) return;
    if (w->lag < 1) w->lag = 1;
    walkLoops[w->ref] = w;
    // No move at the call: the first lands after Lag ticks, and a loop moves before sleeping procs that wake
    // on the same tick.
    Task* t = newTask(nullptr);
    t->walk = std::move(w);
    t->movement = true;
    t->wake = ticks_ + t->walk->lag;
    sleeping_[t->wake].push_back(t);
}

void Interp::walkForget(const Datum* d) {
    if (walkLoops.empty()) return;
    for (auto it = walkLoops.begin(); it != walkLoops.end();) {
        if (it->first == d || it->second->trg == d)
            it = walkLoops.erase(it);
        else
            ++it;
    }
}

Interp::RunResult Interp::walkTick(Task* t) {
    std::shared_ptr<WalkLoop> L = t->walk;
    auto it = walkLoops.find(L->ref);
    if (it == walkLoops.end() || it->second != L) {  // cancelled, replaced, or its atom was deleted
        t->walk.reset();
        t->finished = true;
        return RunResult::Finished;
    }
    Task* saved = curTask;
    curTask = t;
    Value keep = Value::of(L->ref);
    Value keepTrg = L->trg ? Value::of(L->trg) : Value();
    Atom* ref = L->ref;
    Atom* dest = nullptr;
    int dir = 0;
    switch (L->kind) {
        case WalkLoop::Dir:
            dir = L->dir;
            if (L->byVector)
                callMove(*this, ref, {makeVector(*this, L->byX, L->byY, 0, 2), Value(), Value(), Value()});
            else
                stepDir(*this, ref, dir, L->speed);
            break;
        case WalkLoop::To: dest = pathStep(*this, ref, L->trg, L->min); break;
        case WalkLoop::Towards: dest = getStepTowards(*this, ref, L->trg); break;
        case WalkLoop::Away: dest = getStepAway(*this, ref, L->trg, L->max); break;
        case WalkLoop::Rand: dest = getStepRand(*this, ref); break;
    }
    if (dest) moveDM(*this, ref, dest, getDir(*this, ref, dest), L->speed);
    curTask = saved;
    t->movement = true;
    sleepTask(t, L->lag);
    return RunResult::Yielded;
}

void registerMoveOps() {
    reg(0x91, opGetStepTo, "GET_STEP_TO");
    reg(0x175, opGetStepsTo, "GET_STEPS_TO");
    reg(0x181, opBoundPixloc, "BOUND_PIXLOC");
    reg(0x92, opGetStepAway, "GET_STEP_AWAY");
    reg(0x94, opGetStepRand, "GET_STEP_RAND");
    reg(0x86, opStep<false>, "STEP");
    reg(0x87, opStepTo<false>, "STEP_TO");
    reg(0x88, opStepAway<false>, "STEP_AWAY");
    reg(0x89, opStepTowards<false>, "STEP_TOWARDS");
    reg(0x8a, opStepRand<false>, "STEP_RAND");
    reg(0x11e, opStep<true>, "STEP_SPEED");
    reg(0x11f, opStepTo<true>, "STEP_TO_SPEED");
    reg(0x120, opStepAway<true>, "STEP_AWAY_SPEED");
    reg(0x121, opStepTowards<true>, "STEP_TOWARDS_SPEED");
    reg(0x122, opStepRand<true>, "STEP_RAND_SPEED");
    reg(0x8b, opWalk<WalkLoop::Dir, false>, "WALK");
    reg(0x8c, opWalk<WalkLoop::To, false>, "WALK_TO");
    reg(0x8d, opWalk<WalkLoop::Away, false>, "WALK_AWAY");
    reg(0x8e, opWalk<WalkLoop::Towards, false>, "WALK_TOWARDS");
    reg(0x8f, opWalk<WalkLoop::Rand, false>, "WALK_RAND");
    reg(0x123, opWalk<WalkLoop::Dir, true>, "WALK_SPEED");
    reg(0x124, opWalk<WalkLoop::To, true>, "WALK_TO_SPEED");
    reg(0x125, opWalk<WalkLoop::Away, true>, "WALK_AWAY_SPEED");
    reg(0x126, opWalk<WalkLoop::Towards, true>, "WALK_TOWARDS_SPEED");
    reg(0x127, opWalk<WalkLoop::Rand, true>, "WALK_RAND_SPEED");
}

}  // namespace within::vm
