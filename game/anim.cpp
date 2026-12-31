// animate() and flick(): what a client is told when the world tweens or flashes something it can see.
//
// An animate() call is shown as one 0xf0 chain per target and tick: every call of a tick that names or continues
// the target is folded into it, the frame leaves with the tick's diff, and a closing empty chain follows once the
// tween has run its time plus a fixed grace. A call that finds the target's chain still running resends the whole
// chain with the new step appended.
#include <algorithm>
#include <cmath>
#include <cstring>

#include "game.h"

namespace within::game {

namespace {

constexpr uint32_t kAnimEndNow = 1, kAnimParallel = 4, kAnimContinue = 512;
constexpr uint32_t kStepWide = 0x80, kStepChainHead = 0x40000000, kStepParallel = 0x4;
// How long after a tween ends the chain is kept: it closes at the first tick at or past end + 0.35 s.
constexpr double kCloseGraceSec = 0.35;
constexpr double kEps = 1e-4;

struct Call {
    float time = 0, delay = 0;
    int32_t loop = 1;
    uint8_t easing = 0;
    uint32_t flags = 0;
};

Call parseCall(const Value& args) {
    Call c;
    List* l = args.list();
    for (uint32_t k = 0; k < l->size(); ++k) {
        const Value& e = l->at(k);
        if (!e.isString() || !l->assocHas(e)) continue;
        std::string n(e.str()->view());
        Value v = l->assocGet(e);
        if (!v.isNumber()) continue;
        if (n == "time")
            c.time = v.num();
        else if (n == "loop")
            c.loop = int32_t(v.num());
        else if (n == "easing")
            c.easing = uint8_t(uint32_t(int32_t(v.num())));
        else if (n == "flags")
            c.flags = uint32_t(int32_t(v.num()));
        else if (n == "delay")
            c.delay = v.num();
    }
    return c;
}

}  // namespace

double Game::tickSec() const { return double(tickLagMs()) / 1000.0; }

// ---- who sees what ----------------------------------------------------------------------------------------

void Game::knownLose(const void* key, const Session& s) {
    auto [at, end] = knownTo_.equal_range(key);
    for (; at != end; ++at)
        if (at->second == &s) {
            knownTo_.erase(at);
            return;
        }
}

namespace {
const void* objectOf(uint64_t bits) { return reinterpret_cast<const void*>(bits & 0x00ffffffffffffffull); }
bool isObject(uint64_t bits) { return bits >> 63; }
}  // namespace

// The session is over.
void Game::knownForget(Session& s) {
    std::erase_if(knownTo_, [&](const auto& kv) { return kv.second == &s; });
    s.visObjs.clear(), s.imagesIn.clear(), s.imagesLeft.clear();
    imagesOf_.erase(&s), screensOf_.erase(&s.screen);
    std::erase(imagesStale_, &s);
}

// Brings knownTo_ up to date with the client.images lists that changed. What left one stays until the client is told.
void Game::imagesSync() {
    sigDrain();
    while (!imagesStale_.empty()) {
        Session& s = *imagesStale_.back();
        imagesStale_.pop_back();
        if (!s.client.isHeap()) continue;
        const Value v = varOf(s.client, "images");
        const List* l = v.isList() ? v.list() : nullptr;
        watchFor(s.client.ptr(), &s);
        if (l) watchFor(l, &s);
        std::vector<uint64_t>& had = s.imagesIn;
        const size_t n = l ? l->size() : 0, most = std::min(n, had.size());
        size_t head = 0, tail = 0;  // how much of either end is as it was
        while (head < most && had[head] == l->at(uint32_t(head)).bits()) head++;
        while (tail < most - head && had[had.size() - 1 - tail] == l->at(uint32_t(n - 1 - tail)).bits()) tail++;
        for (size_t i = head; i < had.size() - tail; i++)
            if (isObject(had[i])) s.imagesLeft.push_back(objectOf(had[i]));
        std::vector<uint64_t> now;
        for (size_t i = head; i < n - tail; i++) {
            now.push_back(l->at(uint32_t(i)).bits());
            if (isObject(now.back())) knownTo_.emplace(objectOf(now.back()), &s);
        }
        had.erase(had.begin() + long(head), had.end() - long(tail));
        had.insert(had.begin() + long(head), now.begin(), now.end());
    }
}

// The client has been told which images are gone.
void Game::imagesSettle(Session& s) {
    if (!s.client.isHeap()) return;
    for (const void* p : s.imagesLeft) knownLose(p, s);
    s.imagesLeft.clear();
}

// The live sessions seenOrUnseen() has to be asked about `atom` for, in session order: any other does not know it, and
// asking would change nothing.
void Game::mayKnow(const Value& atom, std::vector<Session*>& out) {
    out.clear();
    if (!atom.isHeap()) return;
    imagesSync();
    for (auto [at, end] = knownTo_.equal_range(atom.ptr()); at != end; ++at)
        if (at->second->phase == Session::Phase::Live) out.push_back(at->second);
    const auto before = [](const Session* a, const Session* b) { return a->id < b->id; };
    if (out.size() > 1) {
        std::sort(out.begin(), out.end(), before);
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }
    if (Atom* a = interp_->atomOf(atom)) {  // an image is on no map
        const std::vector<Session*> held(out);
        const int kind = interp_->atomKindOf(a);
        const bool placed = (kind == 1 || kind == 3) && !a->deleted();
        int x = 0, y = 0, z = 0;
        if (placed) interp_->coordsOf(a, x, y, z);
        out.clear();
        size_t next = 0;
        for (auto& kv : sessions_) {
            Session& s = *kv.second;
            if (s.phase != Session::Phase::Live) continue;
            const bool has = next < held.size() && held[next] == &s;
            next += has;
            const Session::Win& w = s.win;
            if (has || atom.identical(s.mob) ||
                (placed && w.set && z == w.z && x > w.x0 && x <= w.x0 + w.sx && y > w.y0 && y <= w.y0 + w.sy) ||
                (kind >= 3 && s.view.find(a, [&](const ViewEnt& e) { return atom.identical(e.obj); })))
                out.push_back(&s);
        }
    }
    if (!sigVerifying()) return;
    for (auto& kv : sessions_) {
        ViewEnt pending;
        if (kv.second->phase == Session::Phase::Live &&
            !std::binary_search(out.begin(), out.end(), kv.second.get(), before) &&
            seenOrUnseen(*kv.second, atom, pending).ok)
            sigMismatch("list of who knows it", atom);
    }
}

// How a session knows an atom: the wire kind of its record, the ref and key it was sent under and the appearance
// it wears now. The session's own mob is bound through its login record.
Game::Seen Game::seenBy(Session& s, const Value& atom) {
    Seen r;
    if (!atom.isHeap()) return r;
    if (atom.identical(s.mob)) {
        r.ok = true, r.kind = 3, r.ref = uint32_t(s.ms.selfRef), r.key = s.ms.selfNetid, r.appid = s.ms.bound;
        r.src = SeenSrc::Own;
        return r;
    }
    const auto same = [&](const auto& e) { return e.tag == atom.ptr()->idKind; };
    if (atom.tag() != Tag::Image)
        if (ViewEnt* e = s.view.find(atom.ptr(), [&](const ViewEnt& x) { return atom.identical(x.obj); })) {
            r.ok = true, r.kind = e->isMob ? 3 : 2, r.ref = e->slot, r.key = e->ref, r.appid = e->appid, r.ent = e;
            return r;
        }
    if (const auto* e = s.screen.find(atom.ptr(), same)) {
        r.ok = true, r.kind = 2, r.ref = e->slot, r.key = e->ver, r.appid = e->appid, r.src = SeenSrc::Screen;
        return r;
    }
    if (const auto* e = s.visObjs.find(atom.ptr(), same)) {
        r.ok = true, r.kind = 2, r.ref = e->slot, r.key = uint16_t(e->ver), r.appid = e->appid, r.src = SeenSrc::Vis;
        return r;
    }
    const auto* img = s.images.find(atom.ptr(), same);
    if (!img && imageAdopt(s, atom)) img = s.images.find(atom.ptr(), same);
    if (img) {
        r.ok = true, r.kind = 13, r.ref = img->id, r.key = 0, r.appid = img->appid, r.src = SeenSrc::Image;
        return r;
    }
    Atom* a = interp_->atomOf(atom);
    if (a && !a->deleted() && interp_->atomKindOf(a) == 1 && s.win.set) {
        int x = 0, y = 0, z = 0;
        interp_->coordsOf(a, x, y, z);
        if (z == s.win.z && x >= 1 && y >= 1 && x <= interp_->maxX() && y <= interp_->maxY()) {
            int cx = x - 1, cy = y - 1;
            if (cx >= s.win.x0 && cx < s.win.x0 + s.win.sx && cy >= s.win.y0 && cy < s.win.y0 + s.win.sy) {
                r.ok = true, r.kind = 1,
                r.ref = uint32_t((z - 1) * interp_->maxX() * interp_->maxY() + cy * interp_->maxX() + cx);
                r.src = SeenSrc::Turf;
            }
        }
    }
    return r;
}

// ---- appearances ------------------------------------------------------------------------------------------

// The target as it is now, as the appearance a tween step names (pixel offsets included: the end state of a
// tween carries them though the bound appearance does not). Frames the client lacks are queued in order.
bool Game::animBody(Session& s, const Seen& seen, const Value& target, std::vector<OutFrame>& frames, uint32_t& appid,
                    bool withPixel) {
    Atom* a = interp_->atomOf(target);
    if (seen.src != SeenSrc::Own && seen.src != SeenSrc::Turf) {
        const bool plain = seen.src == SeenSrc::Obj || seen.src == SeenSrc::Vis;
        if (plain && !a) return false;
        const Look& look = lookOf(target, seen.src == SeenSrc::Image    ? kLookImage
                                          : seen.src == SeenSrc::Screen ? kLookScreen
                                          : withPixel                   ? kLookAtomPx
                                                                        : kLookAtom);
        appid = look.appid;
        eachMissing(s, look, [&](Bytes f, bool) { frames.push_back({ft::Appearance, std::move(f)}); });
        return true;
    }
    std::vector<Bytes> kids;
    OvSink sink = sinkFor(s, kids);
    Bytes body;
    if (seen.src == SeenSrc::Own) {
        body = ownMobBody(s, 0, &sink, withPixel);
    } else {
        if (!a) return false;
        body = turfLiveBody(s, a, &sink);
    }
    Bytes content(body.begin() + 4, body.end());
    appid = seen.src == SeenSrc::Own ? ownApprId(s, content) : appr_.alloc(content);
    for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(appid >> (8 * i));
    for (Bytes& k : kids) frames.push_back({ft::Appearance, std::move(k)});
    if (!appr_.wasSent(s.apprKey(), appid)) frames.push_back({ft::Appearance, std::move(body)});
    appr_.markSent(s.apprKey(), appid);
    return true;
}

// ---- animate() --------------------------------------------------------------------------------------------

// The target as animate() finds it.
Game::Seen Game::seenOrUnseen(Session& s, const Value& target, ViewEnt& pending) {
    Seen seen = seenBy(s, target);
    if (seen.ok || !target.isHeap()) return seen;
    Atom* a = interp_->atomOf(target);
    if (a && !a->deleted() && interp_->atomKindOf(a) == 3) return flickUnseen(s, target, a, pending, true);
    return seen;
}

// A single sequence of several steps that has run out: a call that replaces it starts from what the target looks like.
bool Game::chainSpent(const Session::AnimRun& r) const {
    size_t heads = 0;
    for (const auto& st : r.steps) heads += st.head;
    if (heads != 1 || r.steps.size() < 2 || r.steps[0].loop == -1) return false;
    const Session::AnimStep& h = r.steps[0];
    return h.at + h.pass * float(std::max(h.loop, 1)) <= float(double(tick_ - r.beganTick) * tickSec() * 10.0);
}

// Before animate() sets the target's vars: the appearance it wears now, for the clients that have no chain running
// on it. That is what the first step tweens from.
void Game::animateBegin(const Value& target) {
    pre_.clear();
    begunFor_ = target.ptr();
    fresh_.of = nullptr, fresh_.wanted = false;
    chainPre_.clear();
    if (chainable(target) && !chainOf(target)) chainLook(target, chainPre_);
    mayKnow(target, seers_);
    size_t kept = 0;
    for (Session* asked : seers_) {
        Session& s = *asked;
        ViewEnt pending;
        Seen seen = seenOrUnseen(s, target, pending);
        if (!seen.ok) continue;
        seers_[kept++] = asked;
        bool running = false;
        for (const auto& r : s.anims)
            if (r.key == target.ptr() && r.keyTag == target.ptr()->idKind) running = !chainSpent(r);
        if (running) continue;
        PreState p;
        p.s = &s, p.key = target.ptr();
        if (animBody(s, seen, target, p.frames, p.appid)) pre_.push_back(std::move(p));
    }
    seers_.resize(kept);
}

// Forgets what a chain about to take a new sequence no longer needs, `now` deciseconds after it began. A replaced
// sequence is what its successor blends from, so it goes once the successor has run its pass; parallel ones that are
// over fold into one another.
void Game::animTrim(Session::AnimRun& r, float now, bool parallel) {
    auto over = [&](const Session::AnimStep& h, float grace) {
        return h.loop != -1 && h.at + h.pass * float(std::max(h.loop, 1)) + grace <= now + float(kEps);
    };
    const float grace = float(kCloseGraceSec * 10);
    if (parallel) {
        for (size_t i = 2; i < r.steps.size();) {
            Session::AnimStep &a = r.steps[i - 1], &b = r.steps[i];
            const bool single = i + 1 == r.steps.size() || r.steps[i + 1].head;
            if (a.head && b.head && single && a.flags == kStepParallel && b.flags == kStepParallel && over(a, grace) &&
                over(b, grace)) {
                a.to = b.to;
                r.steps.erase(r.steps.begin() + long(i));
            } else {
                i++;
            }
        }
        return;
    }
    while (true) {
        size_t next = 1;
        while (next < r.steps.size() && !r.steps[next].head) next++;
        if (next >= r.steps.size()) return;
        Session::AnimStep& h = r.steps[next];
        const Session::AnimStep& first = r.steps.front();
        if (!(h.flags & kStepChainHead) || h.at + h.pass > now + float(kEps)) return;
        if (first.loop != -1 && !over(first, grace)) return;
        h.flags = 0;
        r.steps.erase(r.steps.begin(), r.steps.begin() + long(next));
    }
}

void Game::animate(const Value& args, const Value& target, bool named) {
    if (!args.isList() || !target.isHeap()) return;
    Call c = parseCall(args);
    const double lag = tickSec();
    const bool endNow = c.flags & kAnimEndNow;
    // The tag the call's step takes: every call that starts a step of its own draws the next number.
    bool tagged = false;
    auto drawTag = [&]() -> uint16_t {
        if (!tagged) {
            tagged = true;
            ++animTag_;
        }
        return animTag_;
    };
    // Applies the call to `run`, the target's chain in `runs`, or starts one there. `from` is what the target looked like
    // before the call and `to` what it looks like now. Returns the chain, null when the call has none to continue.
    auto apply = [&](std::vector<Session::AnimRun>& runs, Session::AnimRun* run, uint32_t from, uint32_t to) {
        Session::AnimStep st;
        st.time = c.time, st.easing = c.easing, st.to = to;
        const float now = run ? float(double(tick_ - run->beganTick) * lag * 10.0) : 0;
        size_t head = 0;  // of the last sequence
        if (run)
            for (size_t i = 0; i < run->steps.size(); i++)
                if (run->steps[i].head) head = i;
        const bool replaces = named && !(c.flags & (kAnimParallel | kAnimContinue));
        const bool spent = run && replaces && chainSpent(*run);
        auto begin = [&](uint32_t flags) {
            st.head = true, st.at = now + c.delay, st.pass = c.time, st.loop = c.loop, st.flags = flags;
            st.tag = drawTag();
        };
        if (!run || (named && endNow) || spent) {
            if (run) {
                if (!spent) from = run->steps.back().to;
                runs.erase(runs.begin() + (run - runs.data()));
            }
            Session::AnimRun r;
            r.key = target.ptr(), r.keyTag = target.ptr()->idKind;
            begin(endNow ? kAnimEndNow : 0);
            st.at = c.delay;
            st.from = from;
            r.steps.push_back(st);
            r.beganTick = tick_;
            runs.push_back(std::move(r));
            run = &runs.back();
        } else if (!named) {
            // A call with no object continues the chain this tick began.
            if (run->calledTick != tick_) return static_cast<Session::AnimRun*>(nullptr);
            st.from = run->steps.back().to;
            if (endNow) {
                begin(kAnimEndNow);
                run->steps.clear();
            } else if (c.flags & kAnimParallel) {
                begin(kStepParallel);
                contTag_ = st.tag;
            } else {
                st.tag = contTag_;
                run->steps[head].pass += c.time;
            }
            run->steps.push_back(st);
        } else if (c.flags & kAnimContinue) {
            // A call that finds the chain running joins it: the whole chain goes out again with the new step.
            st.from = run->steps.back().to;
            st.tag = contTag_;
            Session::AnimStep& h = run->steps[head];
            h.pass = std::max(h.pass, now - h.at) + c.time;
            run->steps.push_back(st);
        } else {
            animTrim(*run, now, c.flags & kAnimParallel);
            st.from = run->steps.back().to;
            begin((c.flags & kAnimParallel) ? kStepParallel : (kStepChainHead | kStepWide));
            contTag_ = st.tag;
            run->steps.push_back(st);
        }
        run->dirty = true;
        run->calledTick = tick_;
        // The chain is over when the last sequence that replaced the rest is, with those parallel to it.
        float ends = 0;
        bool ever = false;
        for (size_t i = run->steps.size(); i-- > 0;) {
            const Session::AnimStep& h = run->steps[i];
            if (!h.head) continue;
            if (h.loop == -1) ever = true;
            ends = std::max(ends, h.at + h.pass * float(std::max(h.loop, 1)));
            if (h.flags & kStepChainHead) break;
        }
        run->closeTick =
            ever ? -1 : run->beganTick + long(std::ceil((double(ends) / 10.0 + kCloseGraceSec) / lag - kEps));
        return run;
    };
    // animateBegin() has just asked who sees the target.
    if (std::exchange(begunFor_, nullptr) != target.ptr()) mayKnow(target, seers_);
    fresh_.of = nullptr, fresh_.wanted = true;
    for (Session* asked : seers_) {
        Session& s = *asked;
        if (s.phase != Session::Phase::Live) continue;
        Session::AnimRun* run = nullptr;
        for (auto& r : s.anims)
            if (r.key == target.ptr() && r.keyTag == target.ptr()->idKind) run = &r;
        if (!named && !run) continue;
        ViewEnt pending;
        Seen seen = seenOrUnseen(s, target, pending);
        if (!seen.ok) continue;

        std::vector<OutFrame> frames;
        uint32_t to = 0;
        if (!animBody(s, seen, target, frames, to)) continue;
        uint32_t from = to;
        if (!run || chainSpent(*run))
            for (const auto& p : pre_)
                if (p.s == &s && p.key == target.ptr()) {
                    from = p.appid;
                    std::vector<OutFrame> all = p.frames;
                    for (OutFrame& f : frames) all.push_back(std::move(f));
                    frames = std::move(all);
                }
        run = apply(s.anims, run, from, to);
        if (!run) continue;
        run->kind = seen.kind, run->ref = seen.ref, run->ver = seen.key;
        for (OutFrame& f : frames) run->frames.push_back(std::move(f));
    }
    fresh_.wanted = false;
    chainCall(target, named, [&](std::vector<Session::AnimRun>& runs, uint32_t from, uint32_t to) {
        apply(runs, runs.empty() ? nullptr : &runs.front(), from, to);
    });
    pre_.clear();
    fresh_.of = nullptr;
}

// animate(target) alone: the chain ends where it stands. A bare turf's loop is left running on the clients.
void Game::animateStop(const Value& target) {
    if (!target.isHeap()) return;
    chainStop(target);
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        for (size_t i = 0; i < s.anims.size(); i++) {
            Session::AnimRun& r = s.anims[i];
            if (r.key != target.ptr() || r.keyTag != target.ptr()->idKind) continue;
            if (r.beganTick != tick_) s.animStops.push_back(std::move(r));
            s.anims.erase(s.anims.begin() + long(i));
            break;
        }
    }
}

// The 0xf0 for a chain as it stands.
void Game::sendRun(Session& s, Session::AnimRun& r) {
    r.dirty = false;
    const float now = float(double(tick_ - r.beganTick) * tickSec() * 10.0);
    proto::Animate an;
    an.kind = r.kind, an.ref = r.ref, an.ver = r.ver, an.chain = 1;
    an.delay = r.steps.front().at - now;
    for (size_t i = 0; i < r.steps.size(); i++) {
        const auto& st = r.steps[i];
        proto::AnimateStep ps;
        ps.from = st.from, ps.to = st.to, ps.time = st.time, ps.loop = st.loop, ps.easing = st.easing;
        ps.flags = st.flags, ps.tag = st.tag;
        if (i > 0 && st.head) ps.delay = st.at - now;
        an.steps.push_back(ps);
    }
    sendFrame(s, 0x00f0, proto::encodeWorld(proto::WorldMsg(an)));
}

// The empty chain that ends one.
void Game::sendClose(Session& s, const Session::AnimRun& r) {
    proto::Animate an;
    an.kind = r.kind, an.ref = r.ref, an.ver = r.ver, an.chain = 1;
    sendFrame(s, 0x00f0, proto::encodeWorld(proto::WorldMsg(an)));
}

// The appearances the chains changed this tick name, ahead of everything that binds them.
void Game::animPrelude(Session& s) {
    for (auto& r : s.anims) {
        for (const OutFrame& f : r.frames) sendFrame(s, f.type, f.body);
        r.frames.clear();
    }
}

// Whether the client still holds the obj it knows as slot `ref`, key `ver`: in its view or on its screen.
bool Game::heldByClient(const Session& s, uint32_t ref, uint16_t ver) const {
    for (const ViewEnt& e : s.view)
        if (!e.isMob && e.slot == ref && e.ref == ver) return true;
    for (const auto& e : s.screen)
        if (e.slot == ref && e.ver == ver) return true;
    for (const auto& e : s.visObjs)
        if (e.slot == ref && e.ver == ver) return true;
    return false;
}

// Whether anything hangs on the turf a chain runs on: contents, vis_contents either way, an image.
bool Game::turfBears(const Session& s, const Session::AnimRun& r) {
    Atom* t = static_cast<Atom*>(const_cast<void*>(r.key));
    if (t->contents.isList() && t->contents.list()->size() > 0) return true;
    if (std::any_of(s.images.begin(), s.images.end(), [&](const auto& e) { return e.locKind == 7 && e.loc == r.ref; }))
        return true;
    if (holdsVis(t)) return true;
    std::vector<Datum*> holders;
    interp_->visHoldersOf(t, holders);
    return !holders.empty();
}

// The closing frame of each chain of `kind` (or of any other when `only` is false) whose time is up.
void Game::animClose(Session& s, uint8_t kind, bool only) {
    for (size_t i = 0; i < s.anims.size();) {
        auto& r = s.anims[i];
        if ((r.kind == kind) != only) {
            i++;
            continue;
        }
        if (r.closeTick < 0 || tick_ < r.closeTick || r.dirty) {
            i++;
            continue;
        }
        if (r.kind == 2 && !heldByClient(s, r.ref, r.ver)) {
            s.anims.erase(s.anims.begin() + long(i));
            continue;
        }
        if (r.kind != 1 || turfBears(s, r)) sendClose(s, r);
        s.anims.erase(s.anims.begin() + long(i));
    }
}

// The chains this tick changed go out, then the closing frame of each whose time is up. A client image's chain
// and its closing frame went with the image's own update.
void Game::animFlush(Session& s) {
    chainDrive(s);
    for (const auto& r : s.animStops) {
        const bool again = std::any_of(s.anims.begin(), s.anims.end(),
                                       [&](const auto& a) { return a.key == r.key && a.keyTag == r.keyTag; });
        if (!again && (r.kind != 1 || turfBears(s, r))) sendClose(s, r);
    }
    s.animStops.clear();
    for (auto& r : s.anims)
        if (r.dirty) sendRun(s, r);
    animClose(s, 13, false);
}

// ---- flick() ----------------------------------------------------------------------------------------------

// flick(state or icon file, atom). An obj or mob is named by its appearance first (0xc7); a turf or an area has
// no appearance id of its own to name. Then the 0x6c: a state string or an icon file, the atom, and the file the
// state is in.
void Game::flickOn(Session& s, const Seen& seen, const Value& atom, const Value& what) {
    Atom* a = interp_->atomOf(atom);
    bool mover = seen.kind == 2 || seen.kind == 3;
    if (mover) {
        proto::Flick f;
        f.loc = {seen.kind, seen.ref, seen.key};
        f.appid = seen.appid, f.hasAppid = true;
        std::vector<OutFrame> defs;
        uint32_t now = 0;
        if ((seen.src == SeenSrc::Obj || seen.src == SeenSrc::Own) && seen.ent &&
            animBody(s, seen, atom, defs, now, false)) {
            for (OutFrame& d : defs) sendFrame(s, d.type, d.body);
            f.appid = now;
        }
        sendFrame(s, proto::type::Flick, proto::encodeFlick(f));
        s.emptyInView = true;
    }
    const dmb::Appearance* ap = a ? appearanceForType(interp_->prog.types[a->vmFlags]->path) : nullptr;
    uint32_t typeRes = ap ? (ap->iconResIndex == 0xffff ? 0xffffu : ap->iconResIndex) : 0xffffu;
    bool file = !what.isString();
    Bytes b;
    if (file) {
        b.push_back(1);
        put32(b, what.immediateId());
    } else {
        b.push_back(0);
        b.insert(b.end(), what.str()->view().begin(), what.str()->view().end());
        b.push_back(0);
    }
    b.push_back(seen.kind);
    put32(b, seen.ref);
    if (!file)
        put32(b, mover ? liveIconResId(atom, typeRes) : (seen.kind == 4 ? 0xffffu : liveIconResId(atom, typeRes)));
    if (mover) put16(b, seen.key);
    sendFrame(s, 0x006c, b);
}

Game::Seen Game::flickUnseen(Session& s, const Value& atom, Atom* a, ViewEnt& pending, bool reuse) {
    Seen r;
    auto named = s.flickIds.find(atom.ptr());
    if (!s.win.set || (named != s.flickIds.end() && !reuse)) return r;
    int x = 0, y = 0, z = 0;
    interp_->coordsOf(a, x, y, z);
    if (z != s.win.z || x < 1 || y < 1) return r;
    int cx = x - 1, cy = y - 1;
    if (cx < s.win.x0 || cx >= s.win.x0 + s.win.sx || cy < s.win.y0 || cy >= s.win.y0 + s.win.sy) return r;
    Session::CreatedId id = named != s.flickIds.end() ? named->second : objIdFor(a);
    s.flickIds[atom.ptr()] = id;
    pending.obj = atom, pending.slot = id.slot, pending.ref = id.ref, pending.isMob = false;
    r.ok = true, r.kind = 2, r.ref = id.slot, r.key = id.ref, r.ent = &pending;
    r.appid = 0;
    return r;
}

// Forgets the objs a flick() named this tick: the ids belong to the objs, so there is nothing to give back.
void Game::releaseFlickIds(Session& s) { s.flickIds.clear(); }

void Game::flick(const Value& atom, const Value& what) {
    bool file = !what.isString() && !what.isHeap() && !what.isNumber() && uint8_t(what.tag()) == 0x0c &&
                what.immediateId() < dmb_->resourceRefs.size();
    if (!what.isString() && !file) return;
    Atom* a = interp_->atomOf(atom);
    if (!a || a->deleted()) return;
    int kind = interp_->atomKindOf(a);
    std::vector<Session*> asked;
    if (kind == 2) {
        for (auto& kv : sessions_)
            if (kv.second->phase == Session::Phase::Live) asked.push_back(kv.second.get());
    } else {
        mayKnow(atom, asked);
    }
    for (Session* one : asked) {
        Session& s = *one;
        Seen seen = seenBy(s, atom);
        if (kind == 2) {
            // An area is named by its place in the registry.
            seen.kind = 4, seen.ref = a->id(), seen.ok = s.areas.count(seen.ref) != 0;
        }
        ViewEnt pending;
        if (!seen.ok && kind == 3) seen = flickUnseen(s, atom, a, pending);
        if (!seen.ok || (kind != 1 && kind != 2 && kind != 3 && kind != 4)) continue;
        flickOn(s, seen, atom, what);
    }
}

}  // namespace within::game
