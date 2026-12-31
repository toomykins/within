// Objects and the map: instantiation from the loader's tables, the turf grid, areas, containment, the native
// movement procs and world start. See docs/ARCHITECTURE.md, "Objects and atoms".
#include <cstdlib>
#include <algorithm>
#include <cstring>

#include "core/atom.h"
#include "ops.h"

namespace within::vm {

namespace {

constexpr int kBadCoord = 0;

bool truthyVar(const Datum* d, const DmString* name) {
    uint16_t s = d->type()->slotOf(name);
    return s != ObjType::kNoSlot && truthy(d->get(s));
}

}  // namespace

// ---------------------------------------------------------------------------------------------------
// instantiation
// ---------------------------------------------------------------------------------------------------

Value Interp::instantiate(int type) {
    Value v = newDatumOf(type);
    applyPlan(v, type);
    return v;
}

void Interp::applyPlan(const Value& v, int type) {
    const TypeInfo& ti = *prog.types[static_cast<size_t>(type)];
    if (ti.bagHint) v.datum()->reserveBag(ti.bagHint);
    struct Learn {
        const TypeInfo& ti;
        const Value& v;
        ~Learn() {
            if (v.datum()->writtenVars() > ti.bagHint) ti.bagHint = std::min<uint16_t>(v.datum()->writtenVars(), 64);
        }
    } learn{ti, v};
    for (const InitStep& st : ti.plan) {
        switch (st.kind) {
            case InitStep::List: v.datum()->setPendingList(st.slot); break;
            case InitStep::Thunk: callFromNative(st.thunk, v, {}); break;
            case InitStep::Set: v.datum()->set(st.slot, st.val); break;
            case InitStep::Floats: {
                Value l = heap.newList(uint32_t(st.nums->size()));
                for (float f : *st.nums) l.list()->append(Value::number(f));
                if (st.nums->size() == 20) l.list()->setRole(List::kColorMatrix);
                v.datum()->set(st.slot, std::move(l));
                break;
            }
        }
    }
}

void Interp::applyEntries(Datum* d, const std::vector<dmb::TypeVar>& vars) {
    for (const dmb::TypeVar& e : vars) {
        if (e.name.empty()) continue;
        const DmString* nm = heap.strings().find(e.name);
        uint16_t slot = nm ? d->type()->slotOf(nm) : ObjType::kNoSlot;
        if (slot == ObjType::kNoSlot) continue;
        if (e.kind == dmb::VarKind::List) {
            d->setPendingList(slot);
            continue;
        }
        Value v = e.kind == dmb::VarKind::Null    ? Value()
                  : e.kind == dmb::VarKind::Other ? prog.constantFor(e.tag, e.rawVal)
                                                  : prog.defaultFor(e);
        if (storeVisual(d, nm, v)) d->set(slot, std::move(v));
    }
    if (prog.types[d->vmFlags]->movable) boxChanged(static_cast<Atom*>(d));
}

void Interp::applyMapOverride(Datum* d, const dmb::MapPopEntry& e) {
    if (e.thunkWc > 0) {
        if (ProcInfo* th = prog.thunkProc(e.thunkOff, e.thunkWc)) callFromNative(th, Value::of(d), {});
    }
    applyEntries(d, e.overrideVars);
}

// ---------------------------------------------------------------------------------------------------
// atoms
// ---------------------------------------------------------------------------------------------------

Atom* Interp::atomOf(const Value& v) const {
    if (!v.isHeap()) return nullptr;
    switch (v.tag()) {
        case Tag::Obj:
        case Tag::Mob:
        case Tag::Turf:
        case Tag::Area: return static_cast<Atom*>(v.datum());
        default: return nullptr;
    }
}

int Interp::atomKindOf(const Atom* a) const { return prog.types[a->vmFlags]->atomKind; }

Atom* Interp::turfAt(int x, int y, int z) const {
    if (x < 1 || y < 1 || z < 1 || x > maxX_ || y > maxY_ || z > maxZ_) return nullptr;
    return grid_[(size_t(z - 1) * size_t(maxY_) + size_t(y - 1)) * size_t(maxX_) + size_t(x - 1)];
}

Atom* Interp::turfValueAt(const Value& v) const {
    Atom* a = atomOf(v);
    return a && v.tag() == Tag::Turf ? a : nullptr;
}

void Interp::coordsOf(const Atom* a, int& x, int& y, int& z) const {
    x = y = z = kBadCoord;
    const Atom* t = nullptr;
    if (a->tag() == Tag::Turf)
        t = a;
    else if (a->tag() == Tag::Area) {
        if (a->contents.isList() && a->contents.list()->size())
            if (Atom* c = atomOf(a->contents.list()->at(0)); c && c->tag() == Tag::Turf) t = c;
    } else if (a->loc && a->loc->tag() == Tag::Turf)
        t = a->loc;
    if (!t || !t->tile || maxX_ < 1 || maxY_ < 1) return;
    size_t i = t->tile - 1;
    x = int(i % size_t(maxX_)) + 1;
    y = int((i / size_t(maxX_)) % size_t(maxY_)) + 1;
    z = int(i / (size_t(maxX_) * size_t(maxY_))) + 1;
}

List* Interp::contentsOf(Atom* a, bool create) {
    if (!a->contents.isList()) {
        if (!create) return nullptr;
        a->contents = heap.newList();
        if (a->tag() == Tag::Turf) a->contents.list()->hook();
        if (a->tag() != Tag::Area) a->contents.list()->setRole(List::kContents);
    }
    return a->contents.list();
}

Value Interp::contentsView(Atom* a) {
    if (a->tag() != Tag::Area) {
        if (!a->contents.isList()) {
            a->contents = heap.newList();
            if (a->tag() == Tag::Turf) a->contents.list()->hook();
            a->contents.list()->setRole(List::kContents);
        }
        if (!a->contents.list()->size()) emptyContents_ = {a->tag(), a->id()};
        return a->contents;
    }
    auto cached = areaViews_.find(a);
    if (cached != areaViews_.end() && (a->aflags & Atom::kViewFresh)) return cached->second;
    Value out = heap.newList();
    out.list()->setView(List::kAreaContents, Value::of(a));
    if (List* turfs = contentsOf(a, false)) {
        auto tileOf = [&](const Value& v) {
            const Atom* t = atomOf(v);
            return t ? t->tile : 0u;
        };
        auto emit = [&](const Value& tv) {
            out.list()->append(tv);
            if (Atom* t = atomOf(tv))
                if (List* c = contentsOf(t, false))
                    for (const Value& m : *c) {
                        // What reaches over several turfs is there at its own if that is in this area, else at each.
                        if (Atom* o = overhangs_.empty() ? nullptr : atomOf(m);
                            o && o->loc != t && o->loc && o->loc->loc == a)
                            continue;
                        out.list()->append(m);
                    }
        };
        if (std::is_sorted(turfs->begin(), turfs->end(),
                           [&](const Value& p, const Value& q) { return tileOf(p) < tileOf(q); })) {
            for (const Value& tv : *turfs) emit(tv);
        } else {
            std::vector<Value> snap(turfs->begin(), turfs->end());
            std::stable_sort(snap.begin(), snap.end(),
                             [&](const Value& p, const Value& q) { return tileOf(p) < tileOf(q); });
            for (const Value& tv : snap) emit(tv);
        }
    }
    areaViews_[a] = out;
    a->aflags |= Atom::kViewFresh;
    return out;
}

int Interp::iconSize() {
    Value v = Value::number(float(prog.dmb.iconSize()));
    if (const Datum* w = worldDatum_.isHeap() ? worldDatum_.datum() : nullptr)
        if (const uint16_t s = w->type()->slotOf(prog.nm.icon_size); s != ObjType::kNoSlot && !w->get(s).isNull())
            v = w->get(s);
    return v.isNumber() && v.num() > 0 ? int(v.num()) : 32;
}

// Something entered or left `container`: the area it belongs to must compose its contents afresh.
void Interp::touchArea(Atom* container) {
    if (!container) return;
    if (container->tag() == Tag::Turf) container = container->loc;
    if (!container || container->tag() != Tag::Area) return;
    container->aflags &= ~Atom::kViewFresh;
    // A stale view is never read again, but its slots still own a reference to everything it listed: a
    // del() of any of that would find the count short and walk the whole heap for the holder.
    auto it = areaViews_.find(container);
    if (it != areaViews_.end()) {
        Value dead = std::move(it->second);
        areaViews_.erase(it);
    }
}

void Interp::areaContentsOp(Atom* area, bool add, const std::vector<Value>& args) {
    if (!add || !area) return;
    for (const Value& v : args) {
        Atom* t = atomOf(v);
        if (!t || t == area) continue;
        setLoc(t, area);
    }
}

// Index of the turf `t` in `list` by binary search on tile, or -1 when the search does not land on it.
static int64_t findByTile(const List* list, const Atom* t, const Value& want) {
    int64_t lo = 0, hi = int64_t(list->size()) - 1;
    while (lo <= hi) {
        int64_t mid = lo + (hi - lo) / 2;
        const Value& v = list->at(uint32_t(mid));
        if (v.bits() == want.bits()) return mid;
        if (!v.isHeap()) return -1;
        const Atom* m = static_cast<const Atom*>(v.datum());
        if (m->tile == t->tile) return -1;
        if (m->tile < t->tile)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

void Interp::setLoc(Atom* a, Atom* loc) {
    if (loc && loc->deleted()) loc = nullptr;
    // A movable put in an area lands on the first of its turfs (in map order) that lets it Enter, else stays in the area.
    if (loc && loc->tag() == Tag::Area && a->tag() != Tag::Turf && a->tag() != Tag::Area)
        if (Atom* t = placementTurf(loc, a)) loc = t;
    if (loc && a->loc != loc && loc->tag() != Tag::Turf && loc->tag() != Tag::Area)
        for (const Atom* p = loc; p; p = p->loc)
            if (p == a) return;                                    // it would hold itself
    if (a->loc == loc && (!loc || a->tag() == Tag::Turf)) return;  // anything else goes last there
    Value keep = Value::of(a);  // leaving the last container must not free it mid-move
    touchArea(a->loc);
    touchArea(loc);
    forgetTile(a->loc);
    forgetTile(loc);
    if (!overhangs_.empty()) dropOverhang(a);
    opqInSetLoc = true;
    if (Atom* old = a->loc) {
        a->loc = nullptr;
        if (List* c = contentsOf(old, false)) {
            int64_t i = -1;
            // A turf in an area's list: the list is in map order but for the turfs appended since, so a search by
            // tile lands on it or near it; anything it misses falls back to the scan.
            if (a->tile && old->tag() == Tag::Area && c->size() > 64) i = findByTile(c, a, keep);
            if (i < 0) i = c->indexOf(keep);
            if (i >= 0) c->removeAt(static_cast<uint32_t>(i));
        }
    }
    a->loc = loc;
    if (loc) appendOwn(loc, keep);
    opqInSetLoc = false;
    if (a->tag() != Tag::Turf && a->tag() != Tag::Area) boxChanged(a);
}

void Interp::addVisHolder(Datum* d, List* l) {
    l->track();
    visHolders_[l] = reinterpret_cast<uintptr_t>(d);  // a new list holds nothing yet
}

void Interp::visTouched(const List* l) {
    auto it = visHolders_.find(l);
    if (it == visHolders_.end() || (it->second & 1)) return;
    it->second |= 1;
    visDirty_.push_back(l);
}

void Interp::visFreed(const List* l) {
    if (visHolders_.erase(l)) ++visFreedSince_;
}

// Whether list l is, now, a vis_contents that shows d: its holder alive and holding it.
bool Interp::visShows(const List* l, uintptr_t hv, const Datum* d) {
    auto* holder = reinterpret_cast<Datum*>(hv & ~uintptr_t(1));
    if (holder->deleted()) return false;
    uint16_t vc = holder->type()->slotOf(prog.nm.vis_contents);
    if (vc == ObjType::kNoSlot || (holder->peekBits(vc) & 0x00ffffffffffffffULL) != reinterpret_cast<uintptr_t>(l))
        return false;
    for (const Value& e : *l)
        if (e.isHeap() && !e.isString() && !e.isList() && e.datum() == d) return true;
    return false;
}

// Notes each atom the list holds now.
void Interp::visCount(const List* l) {
    for (const Value& e : *l) {
        if (!e.isHeap() || e.isString() || e.isList()) continue;
        std::vector<const List*>& ls = visIndex_[e.datum()];
        if (ls.size() == 1 && !ls[0]) continue;  // crowded
        if (std::find(ls.begin(), ls.end(), l) != ls.end()) continue;
        if (ls.size() >= 32)  // drop the lists that no longer show it before giving up on the list
            std::erase_if(ls, [&](const List* c) {
                auto h = visHolders_.find(c);
                return h == visHolders_.end() || !visShows(c, h->second, e.datum());
            });
        if (ls.size() < 32)
            ls.push_back(l);
        else
            std::vector<const List*>{nullptr}.swap(ls);
    }
}

// The atoms whose vis_contents hold `d` now, by \ref number. Each candidate list is checked as it is now: its holder
// alive, still holding it, and holding d.
void Interp::visHoldersOf(const Datum* d, std::vector<Datum*>& hs) {
    if (visFreedSince_ > visHolders_.size() + 4096) visStale_ = true;
    if (visStale_) {
        visIndex_.clear();
        for (auto& [l, h] : visHolders_) {
            h &= ~uintptr_t(1);
            visCount(l);
        }
        visDirty_.clear();
        visFreedSince_ = 0;
        visStale_ = false;
    } else if (!visDirty_.empty()) {
        std::vector<const List*> dirty;
        dirty.swap(visDirty_);
        for (const List* l : dirty) {
            auto it = visHolders_.find(l);
            if (it == visHolders_.end() || !(it->second & 1)) continue;
            it->second &= ~uintptr_t(1);
            visCount(l);
        }
    }
    auto it = visIndex_.find(d);
    if (it == visIndex_.end()) return;
    auto take = [&](const List* l, uintptr_t hv) {
        if (visShows(l, hv, d)) hs.push_back(reinterpret_cast<Datum*>(hv & ~uintptr_t(1)));
    };
    if (it->second.size() == 1 && !it->second[0]) {
        for (auto& [l, h] : visHolders_) take(l, h);
    } else {
        for (const List* l : it->second) {
            auto h = visHolders_.find(l);
            if (h != visHolders_.end()) take(l, h->second);
        }
    }
    std::sort(hs.begin(), hs.end(), [](const Datum* x, const Datum* y) { return x->idKind < y->idKind; });
    hs.erase(std::unique(hs.begin(), hs.end()), hs.end());
}

// vis_locs: the atoms whose vis_contents hold `d`.
void Interp::refreshVisLocs(Datum* d, const Value& list) {
    List* out = list.list();
    out->resize(0);
    std::vector<Datum*> hs;
    visHoldersOf(d, hs);
    for (Datum* h : hs) out->append(Value::of(h));
}

// A deleted atom leaves every vis_contents that showed it, as it leaves its loc's contents.
void Interp::visUnshow(Datum* d) {
    std::vector<Datum*> hs;
    visHoldersOf(d, hs);
    for (Datum* h : hs) {
        uint16_t vc = h->type()->slotOf(prog.nm.vis_contents);
        const Value& v = h->get(vc);
        if (!v.isList()) continue;
        List* l = v.list();
        for (int64_t i = l->lastIndexOf(Value::of(d)); i >= 0; i = l->lastIndexOf(Value::of(d)))
            l->removeAt(uint32_t(i));
    }
}

// A deleted thing leaves the screen and the images of every client. Its other references read null.
void Interp::clientsUnshow(Datum* d) {
    const Value gone = Value::of(d);
    auto leave = [&](const Value& c) {
        for (const DmString* n : {prog.nm.screen, prog.nm.images}) {
            const uint16_t s = c.datum()->type()->slotOf(n);
            const Value l = s == ObjType::kNoSlot ? Value() : c.datum()->peek(s);
            if (!l.isList()) continue;
            if (const int64_t i = l.list()->indexOf(gone); i >= 0) l.list()->removeAt(uint32_t(i));
        }
    };
    for (const Value& c : clients) leave(c);
    if (connecting_.isHeap()) leave(connecting_);
}

// Whether the atoms below d (by vis_contents) include `target`. Walks only vis_contents edges, once per node.
bool Interp::visReaches(Datum* d, const Datum* target) {
    std::vector<Datum*> todo{d};
    std::unordered_set<const Datum*> seen{d};
    const DmString* vcName = prog.nm.vis_contents;
    while (!todo.empty()) {
        Datum* n = todo.back();
        todo.pop_back();
        uint16_t vc = n->type()->slotOf(vcName);
        if (vc == ObjType::kNoSlot) continue;
        const Value& v = n->get(vc);
        if (!v.isList()) continue;
        for (const Value& e : *v.list()) {
            if (!e.isHeap() || e.isString() || e.isList()) continue;
            Datum* c = e.datum();
            if (c == target) return true;
            if (seen.insert(c).second) todo.push_back(c);
        }
    }
    return false;
}

// Whether a vis_contents list takes e: an obj, mob, turf or image, not there already, and (unless it is a turf) not one
// that shows its holder, however far down. A client's screen or images takes what is not there already, any other list
// everything.
bool Interp::visTakes(const List* l, const Value& e) {
    auto h = visHolders_.find(l);
    if (h == visHolders_.end()) return l->role() != List::kUnique || l->indexOf(e) < 0;
    if (!e.isHeap()) return false;
    switch (e.tag()) {
        case Tag::Obj:
        case Tag::Mob:
        case Tag::Turf:
        case Tag::Image: break;
        default: return false;
    }
    Datum* holder = reinterpret_cast<Datum*>(h->second & ~uintptr_t(1));
    Datum* item = e.datum();
    if (item == holder || l->indexOf(e) >= 0) return false;
    if (item->tag() == Tag::Turf) return true;
    return !visReaches(item, holder);
}

bool Interp::isLazyListName(const DmString* n) const {
    const auto& m = prog.nm;
    return n == m.overlays || n == m.underlays || n == m.vis_contents || n == m.vis_locs || n == m.verbs ||
           n == m.filters;
}

void Interp::setTag(Datum* d, const Value& oldTag, const Value& tag) {
    Value dead;
    if (oldTag.isString()) {
        auto it = tags_.find(oldTag.str());
        if (it != tags_.end() && it->second.datum() == d) {
            dead = std::move(it->second);
            tags_.erase(it);
        }
    }
    if (tag.isString() && tag.str()->len()) tags_[tag.str()] = Value::of(d);
}

Value Interp::locateTag(const DmString* tag) const {
    auto it = tags_.find(tag);
    return it == tags_.end() ? Value() : it->second;
}

Status Interp::undefinedVar(Frame& f, const Value& recv, const DmString* name) {
    const std::string on = isVector(*this, recv)                       ? "pixloc"
                           : recv.isHeap() && recv.tag() == Tag::Image ? ""
                                                                       : typePath(recv);
    return raise(f, "undefined variable %s/var/%s", on.c_str(), name ? std::string(name->view()).c_str() : "?");
}

// ---------------------------------------------------------------------------------------------------
// destruction: the half of Del the VM owns
// ---------------------------------------------------------------------------------------------------

void Interp::datumDestroying(Datum* d) {
    if (!visHolders_.empty() && prog.types[d->vmFlags]->atomRooted) visUnshow(d);
    if (d->rc > 1 && (d->tag() == Tag::Obj || d->tag() == Tag::Mob || d->tag() == Tag::Image)) clientsUnshow(d);
    if (!visIndex_.empty()) visIndex_.erase(d);
    if (!visHolders_.empty()) {  // its list, if it outlives it, shows nothing now
        uint16_t vc = d->type()->slotOf(prog.nm.vis_contents);
        uint64_t bits = vc == ObjType::kNoSlot ? 0 : d->peekBits(vc);
        if ((bits >> 56) == (0x80 | uint64_t(Tag::List))) {  // an owned list, read without taking a reference
            auto it = visHolders_.find(reinterpret_cast<const List*>(bits & 0x00ffffffffffffffULL));
            if (it != visHolders_.end() && (it->second & ~uintptr_t(1)) == reinterpret_cast<uintptr_t>(d)) {
                visHolders_.erase(it);
                ++visFreedSince_;
            }
        }
    }
    if (d == animTarget) animTarget = nullptr;
    if (!tags_.empty()) {
        uint16_t s = d->type()->slotOf(prog.nm.tag);
        if (s != ObjType::kNoSlot && d->get(s).isString()) {
            auto it = tags_.find(d->get(s).str());
            if (it != tags_.end() && it->second.datum() == d) {
                Value dead = std::move(it->second);
                tags_.erase(it);
            }
        }
    }
    if (!iconData.empty()) iconData.erase(d);
    if (!generators.empty()) generators.erase(d);
    if (!savefiles.empty()) saveClosed(*this, d);
    if (!dbObjs.empty()) dbDestroyed(*this, d);
    killProcsOf(d);
    TypeInfo& ti = *prog.types[d->vmFlags];
    if (!ti.atomRooted || ti.atomKind == 0) return;
    auto* a = static_cast<Atom*>(d);
    if (a->tag() == Tag::Area) return;
    // Contents die first, recursively, with their own Del() overrides honoured; then the atom leaves its container.
    if (a->contents.isList()) {
        std::vector<Value> kids(a->contents.list()->begin(), a->contents.list()->end());
        for (Value& k : kids) {
            if (Atom* c = atomOf(k); c && c->loc == a) {
                setLoc(c, nullptr);  // its Del() is in no place, and may keep it from going
                delObject(std::move(k));
            }
        }
        Value held = std::move(a->contents);
        a->contents = Value();
        if (held.list()->rc > 1) heap.sweepReferences(held.list(), 1);
    }
    if (a->loc) setLoc(a, nullptr);
    // The lists an atom serves go with it: a copy held elsewhere reads null afterwards, not a list of a dead atom.
    const auto& m = prog.nm;
    for (const DmString* n : {m.overlays, m.underlays, m.vis_contents, m.vis_locs, m.verbs, m.filters}) {
        uint16_t slot = d->type()->slotOf(n);
        if (slot == ObjType::kNoSlot) continue;
        const Value& v = d->get(slot);
        if (!v.isList() || v.list()->rc <= 1) continue;
        Value l = v;
        d->set(slot, Value());
        if (l.list()->rc > 1) heap.sweepReferences(l.list(), 1);
    }
    if (a->tag() == Tag::Mob && d->rc > 1) endPlayerOf(a);
}

// ---------------------------------------------------------------------------------------------------
// movement
// ---------------------------------------------------------------------------------------------------

namespace {

ProcInfo* userProc(Interp& in, const Atom* a, const char* name) {
    const DmString* n = in.heap.strings().find(name);
    return n ? in.prog.findProc(int(a->vmFlags), n) : nullptr;
}

}  // namespace

// The default mob/Login(): a mob with no loc is moved, by its own Move(), to each turf that is not dense, scanning x
// then y then z, until a Move() says yes or has put it somewhere (vm/tests/data/client/loginplace_*).
void Interp::defaultLogin(Atom* mob) {
    if (!mob || mob->loc) return;
    const Value keep = Value::of(mob);
    for (int z = 1; z <= maxZ_; ++z)
        for (int y = 1; y <= maxY_; ++y)
            for (int x = 1; x <= maxX_; ++x) {
                Atom* t = turfAt(x, y, z);
                if (!t || truthyVar(t, prog.nm.density)) continue;
                ProcInfo* p = userProc(*this, mob, "Move");
                const Value went = p ? callFromNative(p, keep, {Value::of(t)}, keep) : moveAtom(mob, t, 0);
                if (truthy(went) || mob->loc || mob->deleted()) return;
            }
}

// The native bodies behind `..()` in an override, and behind a call no override intercepts.
bool Interp::atomNative(Frame& f, Atom* self, const DmString* name, std::vector<Value>& args, Value& out) {
    std::string_view n = name->view();
    Atom* arg0 = args.empty() ? nullptr : atomOf(args[0]);
    out = Value();
    const UsrScope who(*this, f.usr);
    if (n == "Move") {
        int dir = args.size() > 1 && args[1].isNumber() ? int(args[1].num()) : 0;
        if (PixelSpot spot; !arg0 && !args.empty() && args[0].isHeap() && self->type() &&
                            prog.types[self->vmFlags]->movable && pixelTarget(*this, self, args[0], spot)) {
            out = moveAtom(self, spot.turf, dir, spot.stepX, spot.stepY);
            return true;
        }
        out =
            moveAtom(self, arg0, dir, args.size() > 2 ? numOf(args[2]) : 0.0f, args.size() > 3 ? numOf(args[3]) : 0.0f);
        return true;
    }
    if (n == "Login" && self->tag() == Tag::Mob) {
        defaultLogin(self);
        out = Value::number(1);
        return true;
    }
    if (n == "Enter") {
        out = boolv(enterAllowed(self, arg0, args.size() > 1 ? args[1] : Value()));
        return true;
    }
    if (n == "Exit") {
        out = boolv(exitAllowed(self, arg0, args.size() > 1 ? args[1] : Value()));
        return true;
    }
    if (n == "Cross") {
        // The base rule, not crossAllowed: that asks the override this `..()` came from, and would recurse.
        out = boolv(baseCross(arg0, self));
        return true;
    }
    if (n == "Uncross") {
        out = boolv(true);
        return true;
    }
    if (n == "Bump" && arg0) baseBump(self, arg0);
    if (n == "Entered") basePassed(self, MoveProc::Entered, args);
    if (n == "Exited") basePassed(self, MoveProc::Exited, args);
    if (n == "Entered" || n == "Exited" || n == "Crossed" || n == "Uncrossed" || n == "Bump" || n == "Click" ||
        n == "DblClick" || n == "MouseDrop" || n == "New")
        return true;
    return false;
}

// ---------------------------------------------------------------------------------------------------
// the grid
// ---------------------------------------------------------------------------------------------------

bool Interp::retypeTurf(Atom* turf, int type) {
    if (turf->tag() != Tag::Turf || !turf->tile) return false;
    int x, y, z;
    coordsOf(turf, x, y, z);
    if (!x) return false;
    // What the turf shows stays with the cell; its other vars start over as the new type's.
    Value shown;
    uint16_t was = turf->type()->slotOf(prog.nm.vis_contents);
    if (was != ObjType::kNoSlot && turf->get(was).isList()) shown = turf->get(was);
    turf->retype(prog.types[static_cast<size_t>(type)]->ot.get());
    turf->vmFlags = static_cast<uint32_t>(type);
    if (shown.isList()) {
        uint16_t now = turf->type()->slotOf(prog.nm.vis_contents);
        if (now != ObjType::kNoSlot) turf->set(now, std::move(shown));
    }
    return true;
}

// Runs the Del() of each turf a smaller map leaves out, one tile after the other, and deletes what is on it then, one
// thing after the other: all of it still on the old map. False when one of them gave the map another size, which stands.
bool Interp::cutTiles(int nx, int ny, int nz) {
    const int ox = maxX_, oy = maxY_, oz = maxZ_;
    const DmString* del = heap.strings().find("Del");
    size_t i = 0;
    for (int z = 1; z <= oz; ++z)
        for (int y = 1; y <= oy; ++y)
            for (int x = 1; x <= ox && i < grid_.size(); ++x, ++i) {
                if ((x <= nx && y <= ny && z <= nz) || !grid_[i]) continue;
                const Value keep = Value::of(grid_[i]);
                Atom* t = grid_[i];
                if (ProcInfo* p = del ? prog.findProc(int(t->vmFlags), del) : nullptr) {
                    try {
                        callFromNative(p, keep, {});
                    } catch (const RebootUnwind&) {}
                }
                if (!visHolders_.empty()) {  // it shows nothing now, and nothing shows it
                    visUnshow(t);
                    const uint16_t vc = t->type()->slotOf(prog.nm.vis_contents);
                    if (vc != ObjType::kNoSlot && t->get(vc).isList()) t->get(vc).list()->resize(0);
                }
                while (!t->deleted()) {
                    List* c = contentsOf(t, false);
                    Value on;
                    for (uint32_t k = 0; c && k < c->size() && on.isNull(); ++k)
                        if (Atom* a = atomOf(c->at(k)); a && a->loc == t) on = c->at(k);
                    if (on.isNull()) break;
                    setLoc(atomOf(on), nullptr);
                    delObject(std::move(on));
                }
                if (maxX_ != ox || maxY_ != oy || maxZ_ != oz) return false;
            }
    return true;
}

// Deletes turfs that have no tile any more. What a Del() put on one since stays, in no place.
void Interp::dropTurfs(std::vector<Value> cut) {
    std::vector<Atom*> areas;
    for (const Value& v : cut) {
        Atom* t = atomOf(v);
        t->tile = 0;
        if (const List* c = contentsOf(t, false))
            for (const Value& on : std::vector<Value>(c->begin(), c->end()))
                if (Atom* a = atomOf(on)) setLoc(a, nullptr);
        if (Atom* a = std::exchange(t->loc, nullptr); a && std::find(areas.begin(), areas.end(), a) == areas.end())
            areas.push_back(a);
    }
    for (Atom* a : areas) {
        touchArea(a);
        List* c = contentsOf(a, false);
        if (!c) continue;
        std::vector<Value> stay;
        for (const Value& v : *c)
            if (Atom* t = atomOf(v); !t || t->tag() != Tag::Turf || t->tile) stay.push_back(v);
        c->resize(0);
        for (Value& v : stay) c->append(std::move(v));
    }
    for (Value& v : cut) {
        cutTurfs_.push_back(std::move(v));
        destroyDatum(cutTurfs_.back().datum(), 1);
    }
}

void Interp::resizeGrid(int nx, int ny, int nz) {
    nx = std::max(nx, 0), ny = std::max(ny, 0), nz = std::max(nz, 0);
    if (nx == maxX_ && ny == maxY_ && nz == maxZ_) return;
    if ((nx < maxX_ || ny < maxY_ || nz < maxZ_) && !cutTiles(nx, ny, nz)) return;
    std::vector<Value> reaching;
    for (const auto& o : overhangs_) reaching.push_back(Value::of(o.first));
    for (const Value& v : reaching) dropOverhang(atomOf(v));
    std::vector<Atom*> ng(size_t(nx) * size_t(ny) * size_t(nz), nullptr);
    int ox = maxX_, oy = maxY_, oz = maxZ_;
    for (int z = 1; z <= std::min(oz, nz); ++z)
        for (int y = 1; y <= std::min(oy, ny); ++y)
            for (int x = 1; x <= std::min(ox, nx); ++x) {
                Atom*& src = grid_[(size_t(z - 1) * size_t(oy) + size_t(y - 1)) * size_t(ox) + size_t(x - 1)];
                size_t di = (size_t(z - 1) * size_t(ny) + size_t(y - 1)) * size_t(nx) + size_t(x - 1);
                ng[di] = std::exchange(src, nullptr);
                if (ng[di]) ng[di]->tile = static_cast<uint32_t>(di + 1);
            }
    grid_.swap(ng);
    std::vector<Value> cut;
    for (Atom* t : ng) {
        if (!t) continue;
        cut.push_back(Value::of(t));
        detail::decref(t);
    }
    ++gridGen_;
    ++Datum::watchEpoch;
    maxX_ = nx;
    maxY_ = ny;
    maxZ_ = nz;
    dropTurfs(std::move(cut));
    // Cells the growth adds get a default turf in the default area.
    auto typeOfVar = [&](const char* nm, const char* fallback) {
        Value tn = heap.str(nm);
        Value v = worldVar(tn.str());
        return v.tag() == Tag::DatumType ? int(v.immediateId()) : prog.typeByPath(fallback);
    };
    int dt = typeOfVar("turf", "/turf");
    int da = typeOfVar("area", "/area");
    if (dt < 0) return;
    Atom* area = nullptr;
    for (Atom* a : areas_)
        if (int(a->vmFlags) == da) {
            area = a;
            break;
        }
    for (size_t i = 0; i < grid_.size(); ++i) {
        if (grid_[i]) continue;
        Value v = instantiate(dt);
        auto* t = static_cast<Atom*>(v.datum());
        v.releaseBits();
        t->tile = static_cast<uint32_t>(i + 1);
        grid_[i] = t;
        ++Datum::watchEpoch;
        if (da >= 0) {
            if (!area) {
                Value av = instantiate(da);
                area = static_cast<Atom*>(av.datum());
                av.releaseBits();
                areas_.push_back(area);
            }
            t->loc = area;
            contentsOf(area, true)->append(Value::of(t));
        }
    }
    touchArea(area);
    for (const Value& v : reaching) boxChanged(atomOf(v));
}

void Interp::initWorld() {
    if (worldInitDone_) return;
    worldInitDone_ = true;
    const dmb::Dmb& d = prog.dmb;

    prog.seedGlobals(globals);

    int wt = prog.typeByPath("/world");
    if (wt >= 0) {
        worldDatum_ = heap.newDatum(prog.types[static_cast<size_t>(wt)]->ot.get(), Tag::World);
        worldDatum_.datum()->vmFlags = static_cast<uint32_t>(wt);
        applyPlan(worldDatum_, wt);
    }

    maxX_ = d.grid.maxX;
    maxY_ = d.grid.maxY;
    maxZ_ = d.grid.maxZ;
    const auto& tiles = d.map.tiles;
    size_t n = tiles.size();
    if (n != size_t(maxX_) * size_t(maxY_) * size_t(maxZ_)) {
        maxX_ = d.map.maxX;
        maxY_ = d.map.maxY;
        maxZ_ = d.map.maxZ;
        if (n != size_t(maxX_) * size_t(maxY_) * size_t(maxZ_)) n = 0;
    }
    grid_.assign(n, nullptr);
    const auto& w = d.world;
    int defTurf = w.turfPath.empty() ? prog.typeByPath("/turf") : prog.typeByPath(w.turfPath);
    int defArea = w.areaPath.empty() ? prog.typeByPath("/area") : prog.typeByPath(w.areaPath);
    if (defTurf < 0 || prog.types[size_t(defTurf)]->atomKind != 1) defTurf = prog.typeByPath("/turf");
    if (defArea < 0 || prog.types[size_t(defArea)]->atomKind != 2) defArea = prog.typeByPath("/area");

    // The type of a cell's prefab, or the world's own when it names no turf or area.
    auto resolve = [&](const dmb::MapPopEntry* e, int def, uint8_t kind) {
        return e && e->global >= 0 && prog.types[size_t(e->global)]->atomKind == kind ? e->global : def;
    };
    auto proto = [&](uint32_t pop) { return pop < d.map.protos.size() ? &d.map.protos[pop] : nullptr; };

    struct AreaKey {
        int t;
        uint32_t pop;
        bool operator<(const AreaKey& o) const { return t != o.t ? t < o.t : pop < o.pop; }
    };
    std::map<AreaKey, Atom*> areaCache;
    for (size_t i = 0; i < n; ++i) {
        const dmb::Tile& t = tiles[i];
        const dmb::MapPopEntry *e = proto(t.turfPop), *ae = proto(t.areaPop);
        int tt = resolve(e, defTurf, 1);
        int at = resolve(ae, defArea, 2);
        if (tt < 0) continue;
        Value tv = instantiate(tt);
        auto* turf = static_cast<Atom*>(tv.datum());
        tv.releaseBits();  // the grid owns this reference
        if (e && e->isOverride) applyMapOverride(turf, *e);
        turf->tile = static_cast<uint32_t>(i + 1);
        grid_[i] = turf;
        ++Datum::watchEpoch;
        if (at >= 0) {
            AreaKey key{at, ae && ae->isOverride ? t.areaPop : 0xffffffffu};
            Atom*& area = areaCache[key];
            if (!area) {
                Value av = instantiate(at);
                area = static_cast<Atom*>(av.datum());
                av.releaseBits();
                if (ae && ae->isOverride) applyMapOverride(area, *ae);
                areas_.push_back(area);
            }
            turf->loc = area;
            contentsOf(area, true)->append(Value::of(turf));
        }
    }

    // A legend entry that names several turfs makes the last one; the others are underlays of it, after its own.
    std::map<uint32_t, std::vector<Value>> looks;
    const DmString* under = heap.strings().find("underlays");
    for (const auto& [cell, list] : d.map.turfStacks) {
        Atom* turf = cell < n ? grid_[cell] : nullptr;
        if (!turf || !under) continue;
        auto [it, fresh] = looks.try_emplace(list);
        if (fresh) {
            for (uint32_t pop : d.turfsUnder(list)) {  // the bottom one first, as they are drawn
                const dmb::MapPopEntry& e = d.map.protos[pop];
                Value low = instantiate(e.global);
                if (e.isOverride) applyMapOverride(low.datum(), e);
                it->second.push_back(lookOf(low));
            }
        }
        const uint16_t slot = turf->type()->slotOf(under);
        if (slot == ObjType::kNoSlot) continue;
        Value l = lazyList(turf, slot, under);
        if (l.isList())
            for (size_t k = it->second.size(); k-- > 0;) l.list()->append(it->second[k]);  // the last is the lowest
    }

    // The global initialisers run with the map's areas and turfs already there and none of their New()s run.
    if (prog.globalInit()) callFromNative(prog.globalInit(), Value(), {});

    // Every area's New() first, in creation order; then every turf's, from the last tile down.
    const DmString* newName = heap.strings().find("New");
    auto runNew = [&](Atom* a, bool withLoc = false) {
        ProcInfo* p = newName ? prog.findProc(int(a->vmFlags), newName) : nullptr;
        if (!p) return;
        if (withLoc)  // a placed movable's New(loc), as new() passes it
            callFromNative(p, Value::of(a), {a->loc ? Value::of(a->loc) : Value()});
        else
            callFromNative(p, Value::of(a), {});
    };
    for (Atom* a : std::vector<Atom*>(areas_)) runNew(a);
    // Every few thousand turfs, the empty lists their New()s made are turned back into pending ones, so the blocks
    // are reused by the next turfs' lists.
    constexpr size_t kCompactEvery = 8192;
    Heap::CompactStats batch;
    size_t doneFrom = grid_.size();
    for (size_t i = grid_.size(); i-- > 0;) {
        if (grid_[i]) runNew(grid_[i]);
        if (doneFrom - i >= kCompactEvery) {
            for (size_t j = doneFrom; j-- > i;)
                if (grid_[j]) heap.compactDatum(grid_[j], batch);
            doneFrom = i;
        }
    }

    d.releaseMapTiles();

    // Placed movables, one at a time: each is placed and constructed before the next exists.
    for (const dmb::Placement& pl : d.map.placements) {
        if (pl.typeOrd < 0 || size_t(pl.typeOrd) >= prog.types.size()) continue;
        if (!prog.types[size_t(pl.typeOrd)]->movable) continue;
        Atom* turf = turfAt(pl.x, pl.y, pl.z);
        if (!turf) continue;
        Value mv = instantiate(pl.typeOrd);
        auto* m = static_cast<Atom*>(mv.datum());
        if (pl.typeRef < d.map.protos.size() && d.map.protos[pl.typeRef].isOverride)
            applyMapOverride(m, d.map.protos[pl.typeRef]);
        setLoc(m, turf);
        runNew(m, true);
    }
    worldCompact = heap.compactLists();
    worldCompact.pending += batch.pending;
}

}  // namespace within::vm
