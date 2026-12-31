// The appearance signatures the per-tick diff compares (atomSig, overlaySig, turfSig, an atom's facing and pixel
// offset) and the screen objects' appearances, kept while what they were read from stands. A build reads through
// varOf and the helpers it calls; every datum and list it reads is noted (noteRead), then watched. Core reports a
// watched object's next write, teardown or free to Heap::watchLog, and each lookup first erases the entries built
// from what the log names, so an entry always holds what a fresh build would compute. WITHIN_SIG_VERIFY=1 rebuilds
// on every hit and logs any difference.
#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "core/devenv.h"
#include "game.h"

namespace within::game {

namespace {

bool isDatumTag(Tag t) {
    switch (t) {
        case Tag::Datum:
        case Tag::Image:
        case Tag::Savefile:
        case Tag::Obj:
        case Tag::Mob:
        case Tag::Turf:
        case Tag::World:
        case Tag::Area:
        case Tag::Client: return true;
        default: return false;
    }
}

}  // namespace

struct Game::SigBuild {
    Game& g;
    std::vector<const HeapObject*> deps;
    size_t mintStart;
    std::vector<const HeapObject*>* outer;  // the build this one is part of
    bool outerMint;
    SigBuild(Game& game, const Value& key)
        : g(game), mintStart(game.mint_.size()), outer(game.sigRec_), outerMint(game.sigRecMint_) {
        g.sigRec_ = &deps;
        g.sigRecMint_ = false;
        deps.push_back(key.ptr());
    }
    ~SigBuild() {
        g.sigRec_ = outer;
        if (outer) g.sigRecMint_ = g.sigRecMint_ || outerMint;
    }
};

bool Game::sigVerifying() {
    if (sigVerify_ < 0) {
        const char* v = devEnv("WITHIN_SIG_VERIFY");
        sigVerify_ = v && std::strcmp(v, "1") == 0;
    }
    return sigVerify_ == 1;
}

void Game::sigMismatch(const char* what, const Value& obj) {
    if (sigMismatches_++ < 20) log(std::string("signature cache: stale ") + what + " on " + interp_->typePath(obj));
}

// Tells the clients that what was built of a thing no longer stands.
void Game::entryChanged(const void* key, const SigEntry& e) {
    const bool placed = e.cell && e.cell <= tilesN_;
    if (e.is == SigEntry::Is::Area)
        areaLooks_++;
    else if (placed && e.is == SigEntry::Is::Turf)
        turfChanged(e.cell - 1);
    else if (placed)
        tileChanged(e.cell - 1);
    if (e.shown) screenStale(key);
}

void Game::sigDrainLog() {
    std::vector<const HeapObject*>& changed = heap_.watchLog();
    for (const HeapObject* o : changed) {
        auto it = sigUsers_.find(o);
        if (it == sigUsers_.end()) continue;
        for (const void* key : it->second)
            if (std::less_equal<>()(tiles_.get(), key) && std::less<>()(key, tiles_.get() + tilesN_)) {
                tileChanged(uint32_t(static_cast<const TileMark*>(key) - tiles_.get()));
            } else if (auto e = sigEntries_.find(key); e != sigEntries_.end()) {
                e->second.reset();
                entryChanged(key, e->second);
            } else if (auto w = screensOf_.find(key); w != screensOf_.end()) {
                w->second->screenSeen.stale = true;
            } else if (key == &areasMoved_) {
                areasMoved_++;
            } else if (auto s = imagesOf_.find(key); s != imagesOf_.end()) {
                imagesStale_.push_back(s->second);
            }
        sigUsers_.erase(it);
    }
    changed.clear();
}

// Something about a thing changed that a client with it on its screen is told of.
void Game::screenStale(const void* thing) {
    auto [at, end] = knownTo_.equal_range(thing);
    for (; at != end; ++at) at->second->screenSeen.stale = true;
}

// Drops the entries that no longer hold anything: what they were about is gone or was not looked at since it changed.
void Game::sigSweep() {
    sigDrain();
    const size_t gone = std::erase_if(sigEntries_, [&](const auto& kv) {
        if (!kv.second.bare()) return false;
        entryChanged(kv.first, kv.second);
        return true;
    });
    if (gone) sigGen_++;
    for (uint32_t cell : bareTiles_) tileChanged(cell);
    bareTiles_.clear();
}

// The entry for obj as of now; null for what is not a datum.
Game::SigEntry* Game::sigEntry(const Value& obj) {
    if (!obj.isHeap() || !isDatumTag(obj.tag())) return nullptr;
    sigDrain();
    auto [it, fresh] = sigEntries_.try_emplace(obj.ptr());
    SigEntry& e = it->second;
    if (!fresh && ((e.mintDep && e.mintAt != mint_.size()) || e.dirAt != dirSideGen_)) e.reset();
    if (e.bare()) e.dirAt = dirSideGen_, e.mintDep = false;
    return &e;
}

// Watches o, a list or a datum, for the entry or the session `key` names.
void Game::watchFor(const HeapObject* o, const void* key) {
    if (o->tag() == Tag::List)
        const_cast<List*>(static_cast<const List*>(o))->watch();
    else
        const_cast<Datum*>(static_cast<const Datum*>(o))->watch();
    std::vector<const void*>& users = sigUsers_[o];
    if (!users.empty() && users.back() == key) return;
    users.push_back(key);
    // An object read by an atom that is rebuilt often collects its key many times over.
    if (users.size() >= 64 && (users.size() & (users.size() - 1)) == 0) {
        std::sort(users.begin(), users.end());
        users.erase(std::unique(users.begin(), users.end()), users.end());
    }
}

// Watches what a build read and files the entry under each. False when it read something core cannot watch:
// the part then stays unbuilt.
bool Game::sigCommit(SigBuild& b, const void* key, SigEntry& e) {
    std::sort(b.deps.begin(), b.deps.end());
    b.deps.erase(std::unique(b.deps.begin(), b.deps.end()), b.deps.end());
    for (const HeapObject* o : b.deps)
        if (o->tag() != Tag::List && !isDatumTag(o->tag())) return false;
    for (const HeapObject* o : b.deps) watchFor(o, key);
    // A build that minted holds only while mint_ is the size it started at: one that read an ordinal against the
    // smaller size is rebuilt on the next lookup, as a fresh build would read the larger one.
    if (sigRecMint_) e.mintDep = true;
    e.mintAt = b.mintStart;
    return true;
}

// Builds one part of obj's entry from the raw readers.
void Game::sigBuildPart(const Value& obj, SigEntry& e, uint16_t part) {
    SigBuild b(*this, obj);
    SigEntry built;
    if (part == kHaveOv) {
        built.ov = overlaySigRaw(obj);
        built.ovHash = std::hash<std::string>()(built.ov);
    } else if (part == kHaveTurf) {
        built.turf = turfSigRaw(interp_->atomOf(obj));
    } else if (part == kHaveArea) {
        built.turf = areaSigRaw(interp_->atomOf(obj));
    } else if (part == kHaveNames) {
        built.names = namesOfRaw(obj);
    } else if (part == kHavePose) {
        built.dir = dirOf(obj);
        readPixels(obj, built.px);
        built.iconHash = std::hash<std::string>()(iconStateOf(obj));
        built.holds = holdsVisNow(obj);
    } else {
        for (int p = 0; p < 4; p++)
            if (part == uint16_t(kHaveSig << p)) built.sig[p] = atomSigRaw(obj, p & 1, p & 2);
    }
    if (!sigCommit(b, obj.ptr(), e)) return;
    if (part == kHaveOv)
        e.ov = std::move(built.ov), e.ovHash = built.ovHash;
    else if (part == kHaveTurf || part == kHaveArea)
        e.turf = built.turf;
    else if (part == kHaveNames)
        e.names = std::move(built.names);
    else if (part == kHavePose)
        e.dir = built.dir, e.iconHash = built.iconHash, e.holds = built.holds, std::memcpy(e.px, built.px, sizeof e.px);
    else
        for (int p = 0; p < 4; p++)
            if (part == uint16_t(kHaveSig << p)) e.sig[p] = built.sig[p];
    e.have |= part;
}

// Rebuilds a part that was a hit and logs it when the kept one differs.
void Game::sigVerifyPart(const Value& obj, const SigEntry& e, uint16_t part) {
    if (part == kHaveOv) {
        if (overlaySigRaw(obj) != e.ov) sigMismatch("overlaySig", obj);
    } else if (part == kHaveTurf) {
        if (turfSigRaw(interp_->atomOf(obj)) != e.turf) sigMismatch("turfSig", obj);
    } else if (part == kHaveArea) {
        if (areaSigRaw(interp_->atomOf(obj)) != e.turf) sigMismatch("areaSig", obj);
    } else if (part == kHaveNames) {
        if (namesOfRaw(obj) != e.names) sigMismatch("named turfs", obj);
    } else if (part == kHavePose) {
        int16_t px[4];
        readPixels(obj, px);
        if (dirOf(obj) != e.dir || std::memcmp(px, e.px, sizeof px) != 0 || holdsVisNow(obj) != e.holds ||
            std::hash<std::string>()(iconStateOf(obj)) != e.iconHash)
            sigMismatch("pose", obj);
    } else {
        for (int p = 0; p < 4; p++)
            if (part == uint16_t(kHaveSig << p) && atomSigRaw(obj, p & 1, p & 2) != e.sig[p])
                sigMismatch("atomSig", obj);
    }
}

// obj's entry with the given parts built; null when obj cannot be kept, or inside a build (whose reads must be
// noted by that build, not answered from another entry).
Game::SigEntry* Game::sigParts(const Value& obj, uint16_t parts) {
    if (sigRec_) return nullptr;
    SigEntry* e = sigEntry(obj);
    if (!e) return nullptr;
    for (uint16_t bit = 1; bit <= parts && bit; bit = uint16_t(bit << 1)) {
        if (!(parts & bit)) continue;
        if (e->have & bit) {
            if (sigVerifying()) sigVerifyPart(obj, *e, bit);
            continue;
        }
        sigBuildPart(obj, *e, bit);
        if (!(e->have & bit)) return nullptr;
    }
    return e;
}

uint64_t Game::atomSig(const Value& obj, bool withPixel, bool withVis) {
    const int part = (withPixel ? 1 : 0) | (withVis ? 2 : 0);
    if (SigEntry* e = sigParts(obj, uint16_t(kHaveSig << part))) return e->sig[part];
    return atomSigRaw(obj, withPixel, withVis);
}

std::string Game::overlaySig(const Value& obj) {
    if (!obj.isHeap()) return {};
    if (SigEntry* e = sigParts(obj, kHaveOv)) return e->ov;
    return overlaySigRaw(obj);
}

uint64_t Game::turfSigCached(Atom* t, TurfSeen& seen) {
    SigEntry* e = sigParts(Value::of(t), kHaveTurf);
    seen.loose = !e, seen.mint = e && e->mintDep;
    if (!e) return turfSigRaw(t);
    e->is = SigEntry::Is::Turf, e->cell = t->tile;
    return e->turf;
}

// Everything the view diff compares of an atom.
Game::Pose Game::poseNow(const Value& obj) {
    Pose p;
    if (SigEntry* e = sigParts(obj, kHavePose | kHaveOv | kHaveSig)) {
        if (!e->pose) e->pose = ++screenStamp_;
        p.dir = e->dir;
        std::memcpy(p.px, e->px, sizeof p.px);
        p.sig = e->sig[0], p.ov = e->ovHash, p.icon = e->iconHash, p.holds = e->holds;
        p.stamp = e->pose, p.entry = e;
        return p;
    }
    p.dir = dirOf(obj);
    readPixels(obj, p.px);
    p.sig = atomSigRaw(obj, false, false);
    p.ov = std::hash<std::string>()(overlaySigRaw(obj));
    p.icon = std::hash<std::string>()(iconStateOf(obj));
    p.holds = holdsVisNow(obj);
    return p;
}

// Whether obj's vis_contents names anything. The list is only looked at, so one nobody has written is not made.
bool Game::holdsVisNow(const Value& obj) const {
    const Value v = varOf(obj, "vis_contents");
    return v.isList() && v.list()->size() > 0;
}

Bytes Game::apprFrame(uint32_t id) const {
    Bytes f;
    const Bytes* c = appr_.contentOf(id);
    f.reserve(4 + (c ? c->size() : 0));
    put32(f, id);
    if (c) f.insert(f.end(), c->begin(), c->end());
    return f;
}

Game::Look Game::buildLook(const Value& obj, LookKind kind) {
    Look l;
    l.freed = appr_.freed();
    OvSink sink = [&](const Bytes& body) {
        const uint32_t id = appr_.alloc(Bytes(body.begin() + 4, body.end()));
        if (std::find(l.kids.begin(), l.kids.end(), id) == l.kids.end()) l.kids.push_back(id);
        return id;
    };
    Bytes body;
    struct Keep {
        explicit Keep(ApprArgs* to) { apprKeep = to; }
        ~Keep() { apprKeep = nullptr; }
    } keep(fresh_.wanted ? &fresh_.args : nullptr);
    if (kind == kLookScreen) {
        body = screenFlyweight(obj, &sink);
    } else if (kind == kLookImage) {
        body = imageFlyweight(obj, &sink);
    } else {
        Atom* a = interp_->atomOf(obj);
        body = movableFlyweight(0, interp_->prog.types[a->vmFlags]->path, interp_->atomKindOf(a) == 4, obj, &sink,
                                kind == kLookAtomPx);
    }
    if (fresh_.wanted) fresh_.of = l.kids.empty() ? obj.ptr() : nullptr, fresh_.kind = kind;
    l.appid = appr_.alloc(Bytes(body.begin() + 4, body.end()));
    return l;
}

// Null when `look` is not frozen, or wears something that is not.
std::shared_ptr<Game::Worn> Game::wornOf(const Value& look) {
    if (look.tag() != Tag::Image || !look.datum()->frozen()) return nullptr;
    SigEntry* e = sigEntry(look);
    if (!e) return nullptr;
    if (e->worn && sigVerifying() && buildWorn(look).key != e->worn->key) sigMismatch("worn look", look);
    if (!e->worn) {
        SigBuild b(*this, look);
        auto w = std::make_shared<Worn>(buildWorn(look));
        for (const HeapObject* o : b.deps)
            if (o != look.ptr() && o->tag() != Tag::List) return nullptr;
        if (!sigCommit(b, look.ptr(), *e)) return nullptr;
        e->worn = std::move(w);
    }
    if (sigRec_ && e->mintDep) sigRecMint_ = true;
    return e->worn;
}

// The reference is good until the next call.
const Game::Look& Game::lookOf(const Value& obj, LookKind kind) {
    SigEntry* e = sigRec_ ? nullptr : sigEntry(obj);
    if (!e) return scratchLook_ = buildLook(obj, kind);
    std::unique_ptr<Look>& kept = e->look[kind];
    if (kept && kept->freed == appr_.freed()) {
        if (sigVerifying()) {
            const Look now = buildLook(obj, kind);
            if (now.appid != kept->appid || now.kids != kept->kids) sigMismatch("look", obj);
        }
        return *kept;
    }
    if (kind == kLookScreen) e->shown = true;
    SigBuild b(*this, obj);
    Look l = buildLook(obj, kind);
    if (!sigCommit(b, obj.ptr(), *e)) return scratchLook_ = std::move(l);
    l.stamp = ++screenStamp_;
    if (kept)
        *kept = std::move(l);
    else
        kept = std::make_unique<Look>(std::move(l));
    return *kept;
}

}  // namespace within::game
