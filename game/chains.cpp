// The animate() chains the world is running, kept with their targets. A client that comes to know a target while its
// chain runs (it joins, walks up to it, is shown it on its screen or inside another atom) is sent the chain then, with
// the time already run as a negative delay.
//
// Appearance ids belong to the clients that hold them, so a chain keeps what its steps look like as the arguments the
// appearances are encoded from; they are numbered for each client that is sent the chain.
#include <algorithm>
#include <cmath>

#include "game.h"

namespace within::game {

namespace {

struct Tap {
    ApprArgs args;
    Tap() { apprTap = &args; }
    ~Tap() { apprTap = nullptr; }
};

}  // namespace

// Adds what `target` looks like now to `looks`, children first, and returns its index there.
uint32_t Game::chainLook(const Value& target, std::vector<ApprArgs>& looks) {
    Atom* a = interp_->atomOf(target);
    const int kind = a ? interp_->atomKindOf(a) : 0;
    bool onScreen = false;
    if (kind >= 3) {
        const Value at = varOf(target, "screen_loc");
        onScreen = at.isString() && at.str()->len() > 0;
    }
    if (kind != 1 && std::exchange(fresh_.of, nullptr) == target.ptr() &&
        fresh_.kind == (kind < 3   ? kLookImage
                        : onScreen ? kLookScreen
                                   : kLookAtomPx)) {
        looks.push_back(fresh_.args);
        return uint32_t(looks.size() - 1);
    }
    Tap tap;
    OvSink sink = [&](const Bytes&) {
        looks.push_back(tap.args);
        return uint32_t(looks.size() - 1);
    };
    if (kind == 1) {
        turfLook(a, &sink);
    } else if (kind == 3 || kind == 4) {
        if (onScreen)
            screenFlyweight(target, &sink);
        else
            movableFlyweight(0, interp_->prog.types[a->vmFlags]->path, kind == 4, target, &sink, true);
    } else {
        imageFlyweight(target, &sink);
    }
    looks.push_back(tap.args);
    return uint32_t(looks.size() - 1);
}

// Drops the chains of the objects that were deleted or freed since the last call: another object may be made where one
// was. An image's goes with the image's own delete.
void Game::chainDrain() {
    std::vector<const HeapObject*>& gone = heap_.animatedGone();
    if (gone.empty()) return;
    for (const HeapObject* o : gone) {
        auto it = chains_.find(o);
        const bool image = it != chains_.end() && it->second.image;
        if (it != chains_.end()) chains_.erase(it);
        turfChains_.erase(o);
        if (image) continue;
        for (auto& kv : sessions_)
            std::erase_if(kv.second->anims, [&](const auto& r) { return r.key == o && r.kind != 13; });
    }
    gone.clear();
}

// The running chain of `target`, or null.
Game::Chain* Game::chainOf(const Value& target) {
    if (!target.isHeap()) return nullptr;
    chainDrain();
    auto it = chains_.find(target.ptr());
    if (it == chains_.end()) return nullptr;
    const Session::AnimRun& r = it->second.runs.front();
    // A turf that became another type in place keeps its address, not its animation.
    if ((r.closeTick < 0 || tick_ < r.closeTick) && it->second.type == target.datum()->type()) return &it->second;
    turfChains_.erase(it->first);
    chains_.erase(it);
    return nullptr;
}

bool Game::chainable(const Value& target) {
    if (Atom* a = interp_->atomOf(target)) return !a->deleted() && interp_->atomKindOf(a) != 2;
    return target.tag() == Tag::Image && !target.datum()->deleted();
}

void Game::chainStop(const Value& target) {
    chainDrain();
    turfChains_.erase(target.ptr());
    chains_.erase(target.ptr());
}

// Records the call in the target's own chain; `add` applies it to a list of runs as it does to a client's.
void Game::chainCall(const Value& target, bool named, const ChainAdd& add) {
    std::vector<ApprArgs> pre;
    pre.swap(chainPre_);
    if (!chainable(target)) return;
    Chain* c = chainOf(target);
    if (!c) {
        if (!named || pre.empty()) return;
        c = &chains_[target.ptr()];
        c->type = target.datum()->type();
        c->looks = std::move(pre);
        c->image = target.tag() == Tag::Image;
        target.datum()->markAnimated();
        if (Atom* a = interp_->atomOf(target); a && interp_->atomKindOf(a) == 1) turfChains_.insert(target.ptr());
    }
    // A chain's last look is its last step's end.
    const uint32_t from = uint32_t(c->looks.size() - 1), to = chainLook(target, c->looks);
    add(c->runs, from, to);
    if (c->looks.size() >= 32) chainTrimLooks(*c);
}

// Drops the looks no step names any more.
void Game::chainTrimLooks(Chain& c) {
    std::vector<bool> used(c.looks.size(), false);
    for (const Session::AnimStep& st : c.runs.front().steps) used[st.from] = used[st.to] = true;
    for (size_t i = c.looks.size(); i-- > 0;)  // children come before what wears them
        if (used[i]) {
            for (uint32_t o : c.looks[i].overlays) used[o] = true;
            for (uint32_t u : c.looks[i].underlays) used[u] = true;
        }
    std::vector<uint32_t> at(c.looks.size(), 0);
    size_t n = 0;
    for (size_t i = 0; i < c.looks.size(); i++) {
        if (!used[i]) continue;
        at[i] = uint32_t(n);
        for (uint32_t& o : c.looks[i].overlays) o = at[o];
        for (uint32_t& u : c.looks[i].underlays) u = at[u];
        if (n != i) c.looks[n] = std::move(c.looks[i]);
        n++;
    }
    c.looks.resize(n);
    for (Session::AnimStep& st : c.runs.front().steps) st.from = at[st.from], st.to = at[st.to];
}

// The client has just come to know `target` under (kind, ref, ver): it is sent the chain that runs on it. True when one
// was queued, last in s.anims.
bool Game::chainMeet(Session& s, const Value& target, uint8_t kind, uint32_t ref, uint16_t ver) {
    if (s.phase != Session::Phase::Live) return false;
    Chain* c = chainOf(target);
    if (!c) return false;
    const uint32_t tag = target.ptr()->idKind;
    for (size_t i = 0; i < s.anims.size(); i++) {
        if (s.anims[i].key != target.ptr() || s.anims[i].keyTag != tag) continue;
        if (s.anims[i].dirty) return false;  // on its way already
        s.anims.erase(s.anims.begin() + long(i));
        break;
    }
    std::vector<uint32_t> ids;
    ids.reserve(c->looks.size());
    for (const ApprArgs& look : c->looks) {
        ApprArgs a = look;
        for (uint32_t& o : a.overlays) o = ids[o];
        for (uint32_t& u : a.underlays) u = ids[u];
        Bytes body = atomAppearance(a);
        const uint32_t id = appr_.alloc(Bytes(body.begin() + 4, body.end()));
        for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(id >> (8 * i));
        if (!appr_.wasSent(s.apprKey(), id)) sendFrame(s, ft::Appearance, body);
        appr_.markSent(s.apprKey(), id);
        ids.push_back(id);
    }
    Session::AnimRun r = c->runs.front();
    for (Session::AnimStep& st : r.steps) st.from = ids[st.from], st.to = ids[st.to];
    r.key = target.ptr(), r.keyTag = tag;
    r.kind = kind, r.ref = ref, r.ver = ver;
    r.dirty = true;
    s.anims.push_back(std::move(r));
    return true;
}

// The chains a client meets without being told of their targets one by one: at the first tick after its burst, on the
// body it moves into, and on the turfs its window comes to cover.
void Game::chainDrive(Session& s) {
    const bool first = !s.chainsMet;
    s.chainsMet = true;
    const void* self = s.mob.isHeap() ? s.mob.ptr() : nullptr;
    if (self != s.chainSelf) {
        s.chainSelf = self;
        if (self) chainMeet(s, s.mob, 3, uint32_t(s.ms.selfRef), s.ms.selfNetid);
    }
    if (chains_.empty()) return;
    chainDrain();
    if (first) {
        auto meet = [&](const Value& v, const Seen& seen) {
            if (seen.ok) chainMeet(s, v, seen.kind, seen.ref, seen.key);
        };
        std::vector<Value> known;
        for (const ViewEnt& e : s.view)
            if (e.obj.isHeap() && chains_.count(e.obj.ptr())) known.push_back(e.obj);
        if (Value sv = varOf(s.client, "screen"); sv.isList())
            for (const Value& e : *sv.list())
                if (e.isHeap() && chains_.count(e.ptr())) known.push_back(e);
        for (const Value& v : known) meet(v, seenBy(s, v));
    }
    std::set<const void*> covered;
    for (auto it = turfChains_.begin(); it != turfChains_.end();) {
        const void* key = *it++;
        Value t = Value::of(static_cast<Datum*>(const_cast<HeapObject*>(static_cast<const HeapObject*>(key))));
        if (!chainOf(t)) continue;
        Seen seen = seenBy(s, t);
        if (!seen.ok) continue;
        covered.insert(key);
        if (!s.turfsMet.count(key)) chainMeet(s, t, seen.kind, seen.ref, seen.key);
    }
    s.turfsMet = std::move(covered);
}

// Forgets the chains that have run their time.
void Game::chainSweep() {
    chainDrain();
    if (tick_ % 64 != 0) return;
    for (auto it = chains_.begin(); it != chains_.end();) {
        const long close = it->second.runs.front().closeTick;
        if (close < 0 || tick_ < close) {
            ++it;
            continue;
        }
        turfChains_.erase(it->first);
        it = chains_.erase(it);
    }
}

}  // namespace within::game
