// What a client sees beyond the map and the things on it: its HUD (client.screen), its private images
// (client.images), the sounds played at it, and the turfs that change under it.
//
// Each is a diff of live world state against what this session was last told, run once per tick after the
// scheduler. A session holds no reference to any object it tracks (see Session::ScreenEnt), so DM's own
// refcounting decides when a HUD object or an image dies.
#include <algorithm>
#include <cstring>

#include "game.h"
#include "vm/ops.h"

namespace within::game {

namespace {

constexpr uint8_t kKindRecipe = 0x0c;  // a DDMI recipe, sent plain
constexpr uint16_t kTypeSound = 0x006d, kTypeCellAppearance = 0x00f1, kTypeHud = 0x0076;
constexpr uint8_t kImageLocNone = 0x00, kImageLocObj = 0x01, kImageLocMob = 0x02, kImageLocArea = 0x04,
                  kImageLocTurf = 0x07;

uint32_t idWord(const Value& v) { return v.isHeap() ? v.ptr()->idKind : 0; }

int16_t clamp16(float v) { return int16_t(std::clamp(v, -32768.0f, 32767.0f)); }

// A value that repeats is written once, then ffffffff and the count of further copies less one.
void rleRuns(Bytes& b, const std::vector<uint32_t>& v) {
    for (size_t i = 0; i < v.size();) {
        size_t j = i + 1;
        while (j < v.size() && v[j] == v[i] && j - i < 257) j++;
        put32(b, v[i]);
        if (j - i >= 2) {
            put32(b, 0xffffffffu);
            b.push_back(uint8_t(j - i - 2));
        }
        i = j;
    }
}

}  // namespace

// ---- the icon a live atom wears -------------------------------------------------------------------------

// A resource assigned to `icon` at run time is a reference into the world's resource table; its position there is the
// ordinal the wire names it by. A file() read off disk, or an icon made at run time (a recipe, or pixels), is minted
// into the table past the compiled entries the first time an atom wears it, and the client hears of it before the
// appearance that names it (sendFrame). Anything else (a string) keeps the type's icon.
uint32_t Game::liveIconResId(const Value& obj, uint32_t typeRes) {
    Value iv = varOf(obj, "icon");
    noteRead(iv);
    return iconValueOrd(iv, typeRes);
}

// The ordinal an icon value (a resource, a file(), an /icon datum) is known by; typeRes when it names none.
uint32_t Game::iconValueOrd(const Value& iv, uint32_t typeRes) {
    const bool cachedIcon =
        !iv.isHeap() && uint8_t(iv.tag()) == 0x0c && iv.immediateId() >= vm::Program::kIconCacheBase;
    if ((iv.isHeap() && !iv.isString() && !iv.isList()) || cachedIcon) {
        std::vector<uint8_t> prog;
        if (vm::iconProgram(*interp_, iv, prog)) {
            if (prog.size() == 6 && prog[0] == 0x01 && prog[5] == 0x08) {
                if (sigRec_) sigRecMint_ = true;
                uint32_t ord = prog[1] | prog[2] << 8 | prog[3] << 16 | uint32_t(prog[4]) << 24;
                if (ord < dmb_->resourceRefs.size() + mint_.size()) return ord;  // a compiled or loaded file
            }
            Bytes data = {'D', 'D', 'M', 'I'};
            put32(data, uint32_t(prog.size()));
            data.insert(data.end(), prog.begin(), prog.end());
            return mintBytes(data, kKindRecipe, "");
        }
    }
    if (iv.isHeap() && !iv.isString() && !iv.isList()) {
        uint64_t key = vm::iconDatumKey(*interp_, iv);
        if (!key) return typeRes;
        auto it = iconByContent_.find(key);
        if (it != iconByContent_.end()) return it->second;
        constexpr size_t kMaxIconMint = size_t(128) << 20;
        Bytes data;
        if (!vm::iconFileBytes(*interp_, iv, data) || iconMintBytes_ + data.size() > kMaxIconMint) return typeRes;
        uint32_t before = uint32_t(mint_.size());
        uint32_t ord = mintBytes(data, dmb::kKindIcon, "");
        if (mint_.size() != before) iconMintBytes_ += data.size();
        iconByContent_.emplace(key, ord);
        return ord;
    }
    if (iv.isHeap() || iv.isNull() || iv.isNumber()) return typeRes;
    bool rsc = uint8_t(iv.tag()) == 0x0c;
    if (rsc && iv.immediateId() < dmb_->resourceRefs.size()) return iv.immediateId();
    if (!rsc && !interp_->isFileValue(iv)) return typeRes;
    constexpr uint32_t kNoOrd = 0xffffffffu;
    auto [it, fresh] = iconOrd_.try_emplace(iv.bits(), kNoOrd);
    if (fresh) {
        std::string name;
        uint32_t ord, resId;
        uint8_t kind;
        size_t size;
        if (resourceOrdinal(iv, name, ord, resId, kind, size)) it->second = ord;
    }
    return it->second == kNoOrd ? typeRes : it->second;
}

std::string Game::iconMacroText(const Value& v) {
    constexpr uint32_t kNone = 0xffffffffu;
    uint32_t ord = kNone;
    std::string state;
    if (v.isString()) {
        state = std::string(v.str()->view());
    } else if (v.isHeap() && !v.isList()) {
        if (vm::iconDatumKey(*interp_, v)) {
            ord = iconValueOrd(v, kNone);
        } else if (v.tag() != Tag::World && interp_->typeOf(v) >= 0 &&
                   (interp_->isAtomType(interp_->typeOf(v)) || v.tag() == Tag::Image)) {
            ord = liveIconResId(v, kNone);
            if (Value st = varOf(v, "icon_state"); st.isString()) state = std::string(st.str()->view());
        }
    } else if (!v.isNull() && !v.isNumber()) {
        ord = iconValueOrd(v, kNone);
    }
    if (ord == 0xffffu) ord = kNone;
    char buf[48];
    std::snprintf(buf, sizeof buf, "<IMG CLASS=icon SRC=[0x%x]", ord == kNone ? 0u : 0xc000000u + ord);
    std::string out = buf;
    if (!state.empty()) {
        out += " ICONSTATE='";
        for (char c : state) {
            switch (c) {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                case '\'': out += "&#39;"; break;
                case '"': out += "&#34;"; break;
                default: out += c;
            }
        }
        out += '\'';
    }
    return out + '>';
}

// ---- client.screen ----------------------------------------------------------------------------------------

// The 0x26 body of a screen object: its type's appearance with the live vars over it. The pixel offset rides the
// object's in-view slot, not the flyweight.
Bytes Game::screenFlyweight(const Value& obj, const OvSink* sink) {
    vm::Interp& in = *interp_;
    int t = in.typeOf(obj);
    const std::string& path = in.prog.types[size_t(t)]->path;
    ApprArgs a;
    liveLook(obj, appearanceForType(path), a);
    {  // the verbs it carries: a client finds the verbs of a held thing in the appearance of its slot
        a.verbSection = verbsOf(obj).section;
    }
    a.attrs.pixelX = a.attrs.pixelY = a.attrs.pixelW = a.attrs.pixelZ = 0;
    if (sink) emitWorn(obj, *sink, a);
    return atomAppearance(a);
}

namespace {

struct InUpd {
    uint32_t slot = 0;
    uint16_t ver = 0;
    uint32_t appid = 0;
    uint8_t dir = 2;
    int16_t px = 0, py = 0;
};

// One 0x08 for several off-view slots: the (0xffff x3) position and its binding, the facing, the appearance and
// the pixel offset of each, records ordered by slot.
Bytes offViewUpdates(std::vector<InUpd> recs) {
    std::stable_sort(recs.begin(), recs.end(), [](const InUpd& a, const InUpd& b) { return a.slot < b.slot; });
    Bytes b{0x01, 0x00};
    auto head = [&](const InUpd& r) {
        put32(b, r.slot);
        put16(b, r.ver);
    };
    b.push_back(uint8_t(recs.size()));
    for (auto& r : recs) head(r), put16(b, 0xffff), put16(b, 0xffff), put16(b, 0xffff);
    b.push_back(uint8_t(recs.size()));
    for (auto& r : recs) head(r), put32(b, 0xffff);
    b.push_back(uint8_t(recs.size()));
    for (auto& r : recs) head(r), b.push_back(r.dir ? r.dir : 2);
    b.push_back(uint8_t(recs.size()));
    for (auto& r : recs) head(r), put32(b, r.appid);
    b.push_back(uint8_t(recs.size()));
    for (auto& r : recs) head(r), put16(b, uint16_t(r.px)), put16(b, uint16_t(r.py)), put16(b, 0), put16(b, 0);
    for (int i = 0; i < 3; i++) b.push_back(0);  // bounds, step, vis_contents
    b.push_back(0);                              // particles
    b.push_back(0);                              // tail
    return b;
}

}  // namespace

void Game::screenGain(Session& s, const Value& obj) {
    knownTo_.emplace(obj.ptr(), &s);
    if (++onScreens_[idWord(obj)] == 1) obj.datum()->setOnScreen(true);
}

void Game::screenLose(Session& s, const Session::ScreenEnt& e) {
    knownLose(e.key, s);
    auto it = onScreens_.find(e.tag);
    if (it == onScreens_.end() || --it->second > 0) return;
    onScreens_.erase(it);
    if (auto* d = static_cast<Datum*>(heap_.byId(Tag(e.tag >> 24), e.tag & 0xffffff))) d->setOnScreen(false);
}

// What client.screen has for the client: each live thing once, where it comes first.
std::vector<Value> Game::screenThings(const Value& list) {
    std::vector<Value> out;
    if (!list.isList()) return out;
    const List& l = *list.list();
    out.reserve(l.size());
    PtrIndex met(l.size());
    for (const Value& v : l) {
        const Atom* a = interp_->atomOf(v);
        if (!a || a->deleted() || interp_->typeOf(v) < 0 || met.find(v.ptr())) continue;
        met.insert(v.ptr(), 0);
        out.push_back(v);
    }
    return out;
}

void Game::screenDrive(Session& s) {
    vm::Interp& in = *interp_;
    if (!s.client.isHeap()) return;
    sigDrain();
    Session::ScreenSeen& seen = s.screenSeen;
    const bool same = !seen.stale && seen.whole && seen.freed == appr_.freed() && seen.dirAt == dirSideGen_ &&
                      (!seen.mints || seen.mint == mint_.size());
    if (same && !sigVerifying()) return;
    seen.stale = seen.whole = false;
    seen.freed = appr_.freed(), seen.dirAt = dirSideGen_, seen.mint = mint_.size();
    Value sv = varOf(s.client, "screen");
    watchFor(s.client.ptr(), &s.screen);
    if (sv.isList()) watchFor(sv.list(), &s.screen);
    // The usual tick has the same live entries in the same order. Check their stamps before copying any Values.
    if (sv.isList() && sv.list()->size() == s.screen.size() && !sigRec_ && !sigVerifying()) {
        size_t i = 0;
        for (const Value& obj : *sv.list()) {
            auto& e = s.screen[i];
            Atom* a = in.atomOf(obj);
            if (!a || a->deleted() || e.key != obj.ptr() || e.tag != idWord(obj) || !e.built || in.typeOf(obj) < 0)
                break;
            if (e.sigGen != sigGen_) {
                auto it = sigEntries_.find(e.key);
                if (it == sigEntries_.end()) break;
                e.sigAt = &it->second;
                e.sigGen = sigGen_;
            }
            const auto& sig = *static_cast<const SigEntry*>(e.sigAt);
            const auto& look = sig.look[kLookScreen];
            if (!look || look->stamp != e.built || look->freed != appr_.freed() || !sigStands(sig)) break;
            ++i;
        }
        if (i == s.screen.size()) {
            seen.whole = true;
            return;
        }
    }
    const std::vector<Value> cur = screenThings(sv);
    if (cur.empty() && s.screen.empty()) {
        seen.holds = seen.mints = false, seen.whole = true;
        return;
    }
    const auto entry = [](auto& list, const Value& v) {
        return list.find(v.ptr(), [&](const auto& e) { return e.tag == idWord(v); });
    };
    // Filtering invalid entries or reordering the list may still leave the client up to date.
    if (cur.size() == s.screen.size()) {
        size_t i = 0;
        for (; i < cur.size(); i++) {
            const Session::ScreenEnt* e = &s.screen[i];
            if (e->key != cur[i].ptr() || e->tag != idWord(cur[i])) e = entry(s.screen, cur[i]);
            if (!e || !e->built || lookOf(cur[i], kLookScreen).stamp != e->built) break;
        }
        if (i == cur.size()) {
            seen.whole = true;
            return;
        }
    }

    std::vector<Bytes> apprFrames, kidFrames;
    std::vector<proto::HudSlot> slots;
    std::vector<InUpd> upd;
    std::vector<Bytes> rebinds;
    decltype(s.screen) next;
    // A removal names the object's position in the client's list at that moment, not a ref: each earlier
    // removal in the same batch has already shifted the list. Removals go first, as DM's `-=` usually precedes
    // the `+=` that replaces what it took out; the final list is the same either way.
    std::vector<Bytes> retract;
    size_t removedSoFar = 0, at = 0;
    // The client has one record of an obj that is on its screen and in its view, and the view tells of it.
    const auto inView = [&](const Value& obj) {
        const auto it = [&](const ViewEnt& x) { return !x.isMob && obj.identical(x.obj); };
        return obj.isNull() ? nullptr : s.view.find(obj.ptr(), it);
    };
    // That it is on a screen is part of its signature, but no news to this client.
    const auto unnoticed = [&](const Value& obj, auto change) {
        ViewEnt* e = inView(obj);
        if (e) e->sig ^= dirSig(obj.datum());
        change();
        if (e) e->sig ^= dirSig(obj.datum());
    };
    for (size_t i = 0; i < s.screen.size(); i++) {
        const auto& e = s.screen[i];
        bool still = at < cur.size() && cur[at].ptr() == e.key && idWord(cur[at]) == e.tag;
        if (still) ++at;
        for (size_t j = 0; !still && j < cur.size(); j++) still = cur[j].ptr() == e.key && idWord(cur[j]) == e.tag;
        // The client keeps a thing where it is and puts new ones at the end, whatever order client.screen has now.
        if (still) {
            next.push_back(e);
            continue;
        }
        const Value obj = liveKey(e);
        unnoticed(obj, [&] { screenLose(s, e); });
        slots.push_back({proto::kHudRemove, 0, uint32_t(i - removedSoFar), 0, 0, 0x0001});
        removedSoFar++;
        if (!inView(obj)) retract.push_back(inView08Delta(e.slot, e.ver));
    }
    for (const Value& obj : cur) {
        Session::ScreenEnt* old = entry(next, obj);
        if (!old) unnoticed(obj, [&] { screenGain(s, obj); });
        const Look& look = lookOf(obj, kLookScreen);
        const uint64_t stamp = look.stamp;
        // Unchanged since this client was told of it.
        if (stamp && old && old->built == stamp) continue;
        const uint32_t appid = look.appid;
        bool needSend = false;
        eachMissing(s, look, [&](Bytes f, bool own) {
            (own ? apprFrames : kidFrames).push_back(std::move(f));
            needSend = needSend || own;
        });
        Session::ScreenEnt e;
        if (old)
            e = *old;
        else {
            e.key = obj.ptr(), e.tag = idWord(obj);
            e.slot = interp_->atomOf(obj)->id() + objSlotShift_;
            e.ver = netidFor(obj);
        }
        bool isNew = !old;
        bool changed = old && old->appid != appid;
        e.appid = appid;
        e.built = stamp;
        const SigEntry* now = sigParts(obj, kHavePose);
        e.holds = !now || now->holds, e.mints = !now || now->mintDep;
        if (isNew) {
            InUpd u;
            u.slot = e.slot, u.ver = e.ver, u.appid = appid, u.dir = dirOf(obj);
            u.px = clamp16(varOf(obj, "pixel_x").isNumber() ? varOf(obj, "pixel_x").num() : 0);
            u.py = clamp16(varOf(obj, "pixel_y").isNumber() ? varOf(obj, "pixel_y").num() : 0);
            int x = 0, y = 0, z = 0;
            const ViewEnt* placed = inView(obj);
            if (placed) in.coordsOf(in.atomOf(obj), x, y, z);
            if (!placed || x != placed->x || y != placed->y || z != placed->z) upd.push_back(u);
            slots.push_back({proto::kHudAdd, 0x02, e.slot, e.ver, appid, 0});
            chainMeet(s, obj, 2, e.slot, e.ver);
        } else if (needSend || changed) {
            // A slot already known is rebound to its new appearance, nothing else restated.
            rebinds.push_back(inView08Update(e.slot, e.ver, false, 0, 0, 0, false, 0, true, appid));
            slots.push_back({proto::kHudAdd, 0x02, e.slot, e.ver, appid, 0});
        }
        if (old)
            *old = e;
        else
            next.push_back(e);
    }
    s.screen = std::move(next);
    seen.holds = seen.mints = false, seen.whole = true;
    for (const Session::ScreenEnt& e : s.screen) {
        seen.holds |= e.holds, seen.mints |= e.mints;
        if (!e.built) seen.stale = true;
    }
    if (apprFrames.empty() && kidFrames.empty() && slots.empty() && retract.empty() && rebinds.empty()) return;
    if (same) sigMismatch("screen", s.client);
    for (const Bytes& f : kidFrames) sendFrame(s, ft::Appearance, f);
    for (const Bytes& f : apprFrames) sendFrame(s, ft::Appearance, f);
    if (!slots.empty()) sendFrame(s, kTypeHud, proto::encodeWorld(proto::HudList{slots}));
    // The slots' object records follow the cells of the tick.
    for (const Bytes& r : retract) s.afterCells.push_back({ft::InView, r});
    if (!upd.empty()) s.afterCells.push_back({ft::InView, offViewUpdates(upd)});
    for (Bytes& r : rebinds) s.afterCells.push_back({ft::InView, std::move(r)});
}

// ---- client.images ----------------------------------------------------------------------------------------

// An image's loc as the wire names it: a turf by flat cell index, any other atom by its slot.
void Game::imageLoc(Session& s, const Value& img, uint8_t& kind, uint32_t& id) {
    vm::Interp& in = *interp_;
    Value lv = varOf(img, "loc");
    Atom* loc = in.atomOf(lv);
    kind = kImageLocNone, id = 0xffff;
    if (!loc || loc->deleted()) return;
    switch (in.atomKindOf(loc)) {
        case 1: {
            int x = 0, y = 0, z = 0;
            in.coordsOf(loc, x, y, z);
            int mx = in.maxX(), my = in.maxY();
            if (x < 1 || y < 1 || z < 1 || x > mx || y > my) return;
            kind = kImageLocTurf;
            id = uint32_t((z - 1) * mx * my + (y - 1) * mx + (x - 1));
            return;
        }
        case 2: kind = kImageLocArea, id = loc->id(); return;
        case 3:
            kind = kImageLocObj;
            if (const ViewEnt* e = s.view.find(lv.ptr(), [&](const ViewEnt& x) { return lv.identical(x.obj); }))
                id = e->slot;
            else
                id = objIdFor(loc).slot;
            return;
        case 4:
            kind = kImageLocMob;
            if (lv.identical(s.mob)) {
                id = uint32_t(s.ms.selfRef);
                return;
            }
            // a mob of the map keeps the slot of its placement
            if (const ViewEnt* e = s.view.find(lv.ptr(), [&](const ViewEnt& x) { return lv.identical(x.obj); }))
                id = e->slot;
            else
                id = uint32_t(mobOrdFor(lv));
            return;
    }
}

Bytes Game::imageFlyweight(const Value& img, const OvSink* sink) {
    ApprArgs a;
    liveLook(img, appearanceForType(interp_->prog.types[size_t(interp_->appearanceSourceType(img))]->path), a);
    if (sink) emitWorn(img, *sink, a);
    return atomAppearance(a);
}

// Tells the client of one image as it stands now: its appearance, then the create (no `prev`) or the modify when its
// appearance or loc changed since `prev` was sent.
Session::ImgSent Game::imageEmit(Session& s, const Value& img, const Session::ImgSent* prev) {
    uint8_t kind = 0;
    uint32_t loc = 0;
    imageLoc(s, img, kind, loc);
    Session::ImgSent cur;
    if (prev)
        cur = *prev;
    else
        cur.key = img.ptr(), cur.tag = idWord(img), cur.id = s.nextImageId++;
    const Look& look = lookOf(img, kLookImage);
    if (!(prev && look.stamp && prev->built == look.stamp)) sendMissing(s, look);
    cur.built = look.stamp, cur.appid = look.appid;
    if (prev && prev->appid == cur.appid && prev->locKind == kind && prev->loc == loc) return cur;
    if (!prev && chainMeet(s, img, 13, cur.id, 0)) sendRun(s, s.anims.back());
    proto::ImageOp op;
    op.op = prev ? proto::type::ImageModify : proto::type::ImageCreate;
    op.imageId = cur.id, op.appid = cur.appid, op.locKind = kind;
    if (kind == kImageLocTurf)
        op.cell = loc;
    else
        op.locRef = loc;
    sendFrame(s, op.op, proto::encodeImageOp(op));
    s.afterCells.push_back(
        {ft::InView, Bytes{1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}});  // the update that closes an image op
    cur.locKind = kind, cur.loc = loc;
    return cur;
}

bool Game::imageAdopt(Session& s, const Value& img) {
    if (img.tag() != Tag::Image || !s.client.isHeap() || img.datum()->deleted()) return false;
    Value iv = varOf(s.client, "images");
    if (!iv.isList() || iv.list()->lastIndexOf(img) < 0 || interp_->typePath(img).rfind("/image", 0) != 0) return false;
    s.images.push_back(imageEmit(s, img, nullptr));
    return true;
}

void Game::imageDrive(Session& s, bool creates) {
    vm::Interp& in = *interp_;
    if (!s.client.isHeap()) return;
    Value iv = varOf(s.client, "images");
    std::vector<Value> live;
    if (iv.isList()) {
        PtrIndex seen(iv.list()->size());
        for (const Value& e : *iv.list()) {
            if (!e.isHeap() || e.isString() || e.isList() || in.typeOf(e) < 0) continue;
            if (e.datum()->deleted() || seen.find(e.ptr())) continue;
            seen.insert(e.ptr(), 0);
            live.push_back(e);
        }
    }
    if (live.empty() && s.images.empty()) return;

    std::vector<Session::ImgSent> next;
    for (const Value& img : live) {
        Session::ImgSent* prev = s.images.find(img.ptr(), [&](const auto& p) { return p.tag == idWord(img); });
        if (creates == (prev != nullptr)) {  // this pass is for the other kind
            if (prev) next.push_back(*prev);
            continue;
        }
        next.push_back(imageEmit(s, img, prev));
    }
    if (!creates) {
        s.images = std::move(next);
        return;
    }
    PtrIndex nextAt(next.size());
    for (size_t i = 0; i < next.size(); i++) nextAt.insert(next[i].key, i);
    for (const auto& p : s.images) {
        const size_t* at = nextAt.find(p.key);
        if (at && next[*at].tag == p.tag) continue;
        // The tween on a deleted image ends with it. Left running it would be found again by a later image that is
        // allocated where this one was (the run is keyed by the object's address), and take that image's animate().
        for (size_t i = 0; i < s.anims.size();) {
            Session::AnimRun& r = s.anims[i];
            if (r.kind != 13 || r.key != p.key || r.keyTag != p.tag) {
                i++;
                continue;
            }
            s.anims.erase(s.anims.begin() + long(i));
        }
        proto::ImageOp op;
        op.op = proto::type::ImageDelete;
        op.imageId = p.id;
        sendFrame(s, proto::type::ImageDelete, proto::encodeImageOp(op));
    }
    s.images = std::move(next);
}

// ---- sound ------------------------------------------------------------------------------------------------

// A /sound as the 0x6d frame: the file's resource ordinal (0xffff stops the channel), the repeat, wait and
// channel bytes, and the pan and 3D blocks when the sound sets them. DM volume 0-100 is 0-255 on the wire (the
// double product rounded) and pan -100..100 is 1..255.
bool Game::soundBody(const Value& snd, Bytes& out) {
    auto num = [&](Name n, float def) {
        Value v = varOf(snd, n);
        return v.isNumber() ? v.num() : def;
    };
    proto::Sound s;
    Value file = varOf(snd, "file");
    if (file.isNull()) {
        s.resId = 0xffff;
    } else if (!file.isHeap() && !file.isNumber() && uint8_t(file.tag()) == 0x0c &&
               file.immediateId() < dmb_->resourceRefs.size()) {
        s.resId = file.immediateId();
    } else if (interp_->isFileValue(file)) {
        // sound(file(path)) can name a sample absent from the compiled .rsc.
        s.resId = fileOrdinal(file);
        if (s.resId == 0xffffffffu) s.resId = 0xffff;
    } else {
        return false;
    }
    s.repeat = uint8_t(num("repeat", 0));
    s.wait = uint8_t(num("wait", 0));
    s.volume = uint16_t(double(std::clamp(num("volume", 100), 0.0f, 100.0f)) * 2.55 + 0.5);
    // A channel above 254 goes out as the override word, with the byte before it holding channel mod 254.
    float channel = num("channel", 0);
    if (channel > 254) {
        s.hasMarker = true;
        s.marker |= proto::kSoundChannelOverride;
        s.channelWide = uint16_t(channel);
        s.channel = uint8_t(uint32_t(channel) % 254);
    } else {
        s.channel = uint8_t(channel);
    }
    float freq = num("frequency", 0), pan = num("pan", 0), prio = num("priority", 0), status = num("status", 0),
          env = num("environment", -1);
    if (freq != 0 || pan != 0 || prio != 0 || status != 0 || env != -1) {
        s.hasMarker = true;
        s.marker |= proto::kSoundPanBlock;
        s.pan = uint16_t(128 + int32_t(pan * 1.27f));
        s.frequency = freq;
        s.priority = uint8_t(prio);
        s.status = uint8_t(status);
        s.environment = int8_t(env);
    }
    float x = num("x", 0), y = num("y", 0), z = num("z", 0);
    if (x != 0 || y != 0 || z != 0) {
        s.hasMarker = true;
        s.marker |= proto::kSound3D;
        s.x = x, s.y = y, s.z = z, s.falloff = num("falloff", 1);
    }
    out = proto::encodeSound(s);
    return true;
}

void Game::outputSound(const Value& recv, const Value& snd) {
    Bytes body;
    if (!soundBody(snd, body)) return;
    // Declare the new ordinal to each listener before its first play, even
    // when a different client already heard the same sample.
    const bool disk = interp_->isFileValue(varOf(snd, "file"));
    auto play = [&](Session& s) {
        if (disk) {
            sendMintExtension(s);
            sendUi(s, kTypeSound, body);
        } else {
            sendFrame(s, kTypeSound, body);
        }
    };
    if (recv.tag() == Tag::World) {
        if (recv.immediateId() != 0) return;
        for (auto& kv : sessions_)
            if (kv.second->admitted()) play(*kv.second);
        return;
    }
    if (Session* s = sessionOfMob(recv)) play(*s);
}

// ---- turfs that change under a client ---------------------------------------------------------------------

namespace {

constexpr Name kSigVars[] = {"icon_state",
                             "name",
                             "color",
                             "alpha",
                             "plane",
                             "layer",
                             "blend_mode",
                             "pixel_x",
                             "pixel_y",
                             "pixel_w",
                             "pixel_z",
                             "icon_w",
                             "icon_z",
                             "invisibility",
                             "transform",
                             "filters",
                             "render_source",
                             "render_target",
                             "icon",
                             "luminosity",
                             "maptext",
                             "mouse_opacity",
                             "appearance_flags",
                             "vis_contents",
                             "density",
                             "opacity",
                             "glide_size",
                             "animate_movement",
                             "maptext_width",
                             "maptext_height",
                             "maptext_x",
                             "maptext_y",
                             "vis_flags",
                             "text",
                             "suffix",
                             "gender",
                             "infra_luminosity",
                             "mouse_over_pointer",
                             "screen_loc",
                             "mouse_drag_pointer",
                             "mouse_drop_pointer",
                             "mouse_drop_zone",
                             "override"};
constexpr size_t kSigVarCount = sizeof kSigVars / sizeof kSigVars[0];
static_assert(kSigVarCount <= Game::kMaxSigVars);

uint64_t mix(uint64_t h, uint64_t v) {
    h = (h ^ v) * 0x9e3779b97f4a7c15ull;
    return (h << 31) | (h >> 33);
}

// A value as the signatures see it. Text counts by its content, for new text can take the memory of the old.
uint64_t sigBits(const Value& v) { return v.isString() ? uint64_t(v.str()->hash()) << 32 | v.str()->len() : v.bits(); }

}  // namespace

// The slots of the signature's vars in a type, found once.
const Game::SigSlots& Game::sigSlotsOf(const ObjType* type) {
    auto it = sigSlots_.find(type);
    if (it != sigSlots_.end()) return it->second;
    SigSlots ss;
    for (size_t i = 0; i < kSigVarCount; i++) {
        const DmString* n = interned(kSigVars[i]);
        ss.slot[i] = n ? type->slotOf(n) : ObjType::kNoSlot;
        ss.pixel[i] = std::strncmp(kSigVars[i].text(), "pixel_", 6) == 0;
        ss.vis[i] = std::strcmp(kSigVars[i].text(), "vis_contents") == 0;
    }
    ss.verbs = type->slotOf(interp_->prog.nm.verbs);
    return sigSlots_.emplace(type, ss).first->second;
}

// The part of the hash that tells whether a facing is sent as the thing's own.
uint64_t Game::dirSig(const Datum* d) { return mix(d->dirState() | uint32_t(d->onScreen()), 0); }

// The appearance vars of an atom that reach the wire, as a hash: a change in any is a new appearance. A list is walked,
// for a filter or colour list changes in place.
uint64_t Game::atomSigRaw(const Value& obj, bool withPixel, bool withVis) {
    uint64_t h = 0xcbf29ce484222325ull;
    if (!obj.isHeap() || obj.isString() || obj.isList()) return h;
    noteRead(obj);
    const Datum* d = obj.datum();
    const SigSlots& ss = sigSlotsOf(d->type());
    static const Value kNull;
    for (size_t i = 0; i < kSigVarCount; i++) {
        if ((!withPixel && ss.pixel[i]) || (!withVis && ss.vis[i])) continue;
        const Value& v = ss.slot[i] == ObjType::kNoSlot ? kNull : d->peek(ss.slot[i]);
        h = mix(h, sigBits(v));
        if (!v.isHeap() || v.isString()) continue;
        if (v.isList()) noteRead(v);
        if (v.isList()) {
            for (const Value& e : *v.list()) {
                h = mix(h, sigBits(e));
                const Value* sub = &e;
                if (interp_->isFilter(e)) noteRead(e), sub = &e.datum()->peek(0);  // its parameters
                if (sub->isList()) noteRead(*sub);
                if (sub->isList())
                    for (const Value& k : *sub->list())
                        h = mix(h, sigBits(k)), h = mix(h, sigBits(sub->list()->assocGet(k)));
            }
            if (v.list()->hasAssoc())
                for (const Value& k : *v.list()) h = mix(h, sigBits(v.list()->assocGet(k)));
        } else if (isType(v, "/matrix")) {
            static constexpr Name kCells[] = {"a", "b", "c", "d", "e", "f"};
            for (Name c : kCells) h = mix(h, varOf(v, c).bits());
        }
    }
    if (const Value& v = ss.verbs == ObjType::kNoSlot ? kNull : d->peek(ss.verbs); v.isList()) {
        const VerbSet& verbs = verbsOf(obj);
        if (&verbs != &verbsOfType(interp_->typeOf(obj))) h = mix(h, uint64_t(uintptr_t(&verbs)));
    }
    return h ^ dirSig(d);
}

// What a client needs to redraw a turf: its type, those vars and what it wears. Worked out once a tick, however
// many clients look at it.
uint64_t Game::turfSig(Atom* t) {
    size_t idx = t->tile ? size_t(t->tile - 1) : size_t(-1);
    TurfSeen none{};
    if (idx >= interp_->gridSize()) return turfSigCached(t, none);
    mapSync();
    TurfSeen& seen = sigCache_[idx];
    if (seen.at != seenAt()) seen.sig = turfSigCached(t, seen), seen.at = seenAt() & (~0ull >> 2);
    return seen.sig;
}

void Game::turfChanged(uint32_t cell) {
    if (tilesOf_ != interp_->gridGen()) return;  // a tile of the map as it was: mapSync() starts all of it again
    turfLog_.push_back(cell);
    if (cell >= sigCache_.size()) return;
    // turfSig() gives one answer in a tick. A client that was served in this one had the tile in its window, so the
    // answer is what was kept for it, whether or not it was asked for again.
    const int w = interp_->maxX(), h = interp_->maxY();
    const int x = int(cell) % w, y = int(cell) / w % h, z = int(cell) / (w * h) + 1;
    const auto had = [&](const auto& kv) {
        const auto& win = kv.second->win;
        return kv.second->ground.tick == tick_ && win.set && win.z == z && x >= win.x0 && y >= win.y0 &&
               x < win.x0 + win.sx && y < win.y0 + win.sy;
    };
    const bool served = served_ == tick_ && std::any_of(sessions_.begin(), sessions_.end(), had);
    if (served && sigCache_[cell].at) sigCache_[cell].at = seenAt() & (~0ull >> 2);
    if (sigCache_[cell].at == seenAt()) turfAgain_.push_back(cell);
}

// Before a tick's work: what the clients have all read goes, and all of it when a client does not keep up.
void Game::turfLogStep() {
    uint64_t read = turfLogEnd();
    for (const auto& kv : sessions_) {
        const Session& s = *kv.second;
        if (s.phase != Session::Phase::Live) continue;
        if (s.ground.done) read = std::min(read, s.ground.at);
        if (s.naming.known) read = std::min(read, s.naming.at);
    }
    constexpr size_t kMost = 1 << 16;
    if (turfLogEnd() - read > kMost) read = turfLogEnd();
    if (read > turfLogFrom_) {
        turfLog_.erase(turfLog_.begin(), turfLog_.begin() + long(read - turfLogFrom_));
        turfLogFrom_ = read;
    }
    for (uint32_t cell : turfAgain_) turfLog_.push_back(cell);
    turfAgain_.clear();
}

// Whether a turf wears overlays or underlays (a map decal, a paint coat).
bool Game::turfWears(Atom* t) {
    static constexpr Name kWorn[] = {"overlays", "underlays"};
    bool wears = false;
    for (Name n : kWorn) {
        const DmString* ds = interned(n);
        uint16_t sl = ds ? t->type()->slotOf(ds) : ObjType::kNoSlot;
        if (sl == ObjType::kNoSlot) continue;
        const Value& lv = t->peek(sl);
        noteRead(lv);
        if (lv.isList() && lv.list()->size() > 0) wears = true;
    }
    return wears;
}

uint64_t Game::turfSigRaw(Atom* t) {
    Value tv = Value::of(t);
    noteRead(tv);
    uint64_t h = mix(atomSig(tv, true, true), t->vmFlags);
    // A turf's facing is part of its appearance.
    if (const DmString* dn = interned("dir")) {
        uint16_t sl = t->type()->slotOf(dn);
        h = mix(h, sl == ObjType::kNoSlot ? uint64_t(dirOf(tv)) : t->peek(sl).bits());
    }
    // What it wears is read only when it wears something.
    if (turfWears(t)) {
        std::string ov = overlaySig(tv);
        for (unsigned char c : ov) h = mix(h, c);
    }
    return h;
}

void Game::seedCells(Session& s) {
    s.cellSig.clear();
    s.cellLive.clear();
    s.cellArea.clear();
    s.ground.done = false;
    if (!s.win.set) return;
    vm::Interp& in = *interp_;
    int maxx = in.maxX(), maxy = in.maxY();
    s.cellSig.assign(size_t(s.win.sx) * size_t(s.win.sy), 0);
    s.cellArea.assign(s.cellSig.size(), 0);
    for (int y = s.win.y0; y < s.win.y0 + s.win.sy; y++)
        for (int x = s.win.x0; x < s.win.x0 + s.win.sx; x++) {
            if (x < 0 || y < 0 || x >= maxx || y >= maxy) continue;
            const size_t idx = size_t(y - s.win.y0) * size_t(s.win.sx) + size_t(x - s.win.x0);
            if (Atom* t = in.turfAt(x + 1, y + 1, s.win.z)) s.cellSig[idx] = turfSig(t);
            s.cellArea[idx] = areaIndexAt(x + 1, y + 1, s.win.z);
        }
}

uint32_t Game::turfRowAppid(Session& s, Atom* t, int x, int y, int z) {
    if (s.win.set && z == s.win.z && x - 1 >= s.win.x0 && y - 1 >= s.win.y0 && x - 1 < s.win.x0 + s.win.sx &&
        y - 1 < s.win.y0 + s.win.sy) {
        size_t idx = size_t(y - 1 - s.win.y0) * size_t(s.win.sx) + size_t(x - 1 - s.win.x0);
        // A cell the client was told about and that has not changed since: the id it was sent under.
        if (idx < s.cellSig.size() && idx < s.winCells.size() && s.cellSig[idx] != 0 && s.cellSig[idx] == turfSig(t)) {
            auto it = s.cellLive.find(idx);
            return it == s.cellLive.end() ? s.winCells[idx] : it->second;
        }
    }
    // Any other turf, or one that changed since the last refresh: its appearance as it is now.
    std::vector<Bytes> kids;
    OvSink sink = sinkFor(s, kids);
    Bytes body = turfLiveBody(s, t, &sink);
    Bytes content(body.begin() + 4, body.end());
    uint32_t appid = appr_.alloc(content);
    for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(appid >> (8 * i));
    for (const Bytes& k : kids) sendFrame(s, ft::Appearance, k);
    if (!appr_.wasSent(s.apprKey(), appid)) sendFrame(s, ft::Appearance, body);
    appr_.markSent(s.apprKey(), appid);
    return appid;
}

// A turf's appearance as it is now.
Bytes Game::turfLiveBody(Session&, Atom* t, const OvSink* sink) { return turfLook(t, sink); }

Bytes Game::turfLook(Atom* t, const OvSink* sink) { return turfFlyweight(0, int(t->vmFlags), t, sink); }

// The cells of the window whose turf is not what the client was told: a new appearance and a 0xf1 naming the
// cells. A cell outside the window reaches the client with the next window slide.
void Game::refreshTurfs(Session& s) {
    struct Timed {
        uint64_t& ns;
        std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
        ~Timed() {
            ns += uint64_t(
                std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
        }
    } timed{cellRefreshNs_};
    if (!s.win.set || s.cellSig.size() != size_t(s.win.sx) * size_t(s.win.sy)) return;
    tilesSync();
    vm::Interp& in = *interp_;
    const int maxx = in.maxX(), maxy = in.maxY(), sx = s.win.sx, sy = s.win.sy;
    Session::Ground& was = s.ground;
    const bool still = was.done && !was.loose && was.map == tilesGen_ && was.areas == areasMoved_ &&
                       was.dirAt == dirSideGen_ && (!was.mints || was.mint == mint_.size()) && was.at >= turfLogFrom_ &&
                       turfLogEnd() - was.at < s.cellSig.size();
    std::vector<uint32_t> look;  // the cells to compare when the ground is that of the last time, in order
    if (still) {
        const uint32_t level = uint32_t(maxx) * uint32_t(maxy), base = uint32_t(s.win.z - 1) * level;
        for (uint64_t i = was.at; i < turfLogEnd(); i++) {
            const uint32_t c = turfLog_[size_t(i - turfLogFrom_)] - base;
            if (c >= level) continue;
            const int x = int(c) % maxx - s.win.x0, y = int(c) / maxx - s.win.y0;
            if (x >= 0 && y >= 0 && x < sx && y < sy) look.push_back(uint32_t(y * sx + x));
        }
        std::sort(look.begin(), look.end());
        look.erase(std::unique(look.begin(), look.end()), look.end());
    }
    const bool nothing = still && look.empty() && was.areaLooks == areaLooks_;
    was = {nothing,     false,      still && was.mints, turfLogEnd(), tilesGen_,
           areasMoved_, areaLooks_, dirSideGen_,        mint_.size(), tick_};
    served_ = tick_;
    if (nothing && !sigVerifying()) return;

    std::vector<CellLook> cells;
    std::set<uint32_t> areas;  // to look at for changes: those the client holds, and those a turf came into
    for (const auto& a : s.areas) areas.insert(a.first);
    std::vector<Bytes> appr;
    const auto compare = [&](size_t idx) {
        const int x = s.win.x0 + int(idx) % sx, y = s.win.y0 + int(idx) / sx;
        if (x < 0 || y < 0 || x >= maxx || y >= maxy) return;
        Atom* t = in.turfAt(x + 1, y + 1, s.win.z);
        if (!t) return;
        uint64_t sig = turfSig(t);
        const TurfSeen& seen = sigCache_[size_t(t->tile - 1)];
        if (seen.mint) s.ground.mints = true;
        if (seen.loose) s.ground.loose = true;
        const uint32_t area = t->loc ? t->loc->id() : 0;
        if (sig == s.cellSig[idx] && area == s.cellArea[idx]) return;
        if (still && !std::binary_search(look.begin(), look.end(), uint32_t(idx))) sigMismatch("cell", Value::of(t));
        s.cellSig[idx] = sig;
        s.cellArea[idx] = area;
        areas.insert(area);
        if (holdsVis(t) || s.visTurfItems.count(uint32_t(t->tile - 1)))
            s.visTurfPending.push_back(uint32_t(t->tile - 1));
        std::vector<Bytes> kids;
        OvSink sink = sinkFor(s, kids);
        Bytes body = turfLiveBody(s, t, &sink);
        Bytes content(body.begin() + 4, body.end());
        uint32_t appid = appr_.alloc(content);
        for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(appid >> (8 * i));
        for (Bytes& k : kids) appr.push_back(std::move(k));
        if (!appr_.wasSent(s.apprKey(), appid)) appr.push_back(body);
        appr_.markSent(s.apprKey(), appid);
        cells.push_back({uint32_t((s.win.z - 1) * maxx * maxy + y * maxx + x), appid, area});
        s.cellLive[idx] = appid;
    };
    if (still && !sigVerifying()) {
        for (uint32_t idx : look) compare(idx);
    } else {
        for (size_t idx = 0; idx < s.cellSig.size(); idx++) compare(idx);
        for (uint32_t index : std::set<uint32_t>(s.cellArea.begin(), s.cellArea.end())) watchArea(index);
    }
    const AreaBinds binds = bindAreas(s, areas, appr);
    was.done = true;
    if (cells.empty() && binds.empty()) return;
    if (nothing) sigMismatch("ground", s.client);
    for (const Bytes& b : appr) sendFrame(s, ft::Appearance, b);
    sendCells(s, cells, binds);
}

// [count u16] the flat cell indices, then each cell's appearance, then each cell's area, the last two as plain literal
// runs, then the looks of areas.
void Game::sendCells(Session& s, const std::vector<CellLook>& cells, const AreaBinds& binds) {
    size_t i = 0;
    do {
        const size_t n = std::min<size_t>(0xffff, cells.size() - i);
        Bytes b;
        put16(b, uint16_t(n));
        for (size_t k = 0; k < n; k++) put32(b, cells[i + k].index);
        if (n) {
            std::vector<uint32_t> apps(n), regs(n);
            for (size_t k = 0; k < n; k++) apps[k] = cells[i + k].appid, regs[k] = cells[i + k].area;
            rleRuns(b, apps);
            rleRuns(b, regs);
        }
        i += n;
        if (i == cells.size() && !binds.empty()) putAreaBinds(b, binds);
        sendFrame(s, kTypeCellAppearance, b);
    } while (i < cells.size());
}

namespace {

// A teardown: one record in the New array, everything else empty.
bool isRetraction(const Bytes& b) {
    if (b.size() < 2 || b[0] != 0x01 || b[1] == 0) return false;
    size_t rest = 2 + 6 * size_t(b[1]);
    if (rest > b.size() || b.size() - rest < 9 || b.size() - rest > 10) return false;
    for (size_t i = rest; i < rest + 9; i++)
        if (b[i]) return false;
    return b.size() - rest == 9 || b[rest + 9] == 0;
}

// The last record for each id, ordered by id.
template <class T, class K>
void lastPerId(std::vector<T>& v, K id) {
    if (v.size() < 2) return;
    std::stable_sort(v.begin(), v.end(), [&](const T& a, const T& b) { return id(a) < id(b); });
    size_t kept = 0;
    for (size_t i = 0; i < v.size(); i++) {
        if (i + 1 < v.size() && id(v[i + 1]) == id(v[i])) continue;  // a later record for this id follows
        if (kept != i) v[kept] = std::move(v[i]);
        kept++;
    }
    v.resize(kept);
}

}  // namespace

std::vector<Bytes> splitInView(proto::InView08 all) {
    constexpr size_t kMax = 250;
    lastPerId(all.neu, [](const proto::InViewRec& r) { return r.id; });
    lastPerId(all.pos, [](const proto::InViewPos& r) { return r.rec.id; });
    lastPerId(all.bind, [](const proto::InViewBind& r) { return r.rec.id; });
    lastPerId(all.dir, [](const proto::InViewDir& r) { return r.rec.id; });
    lastPerId(all.appearance, [](const proto::InViewAppearance& r) { return r.rec.id; });
    lastPerId(all.pixel, [](const proto::InViewPixel& r) { return r.rec.id; });
    lastPerId(all.bounds, [](const proto::InViewBounds& r) { return r.rec.id; });
    lastPerId(all.step, [](const proto::InViewStep& r) { return r.rec.id; });
    lastPerId(all.visContents, [](const proto::InViewVisContents& r) { return r.rec.id; });
    std::vector<uint32_t> ids;
    auto each = [&](auto&& take) {
        take(&proto::InView08::pos), take(&proto::InView08::bind), take(&proto::InView08::dir);
        take(&proto::InView08::appearance), take(&proto::InView08::pixel), take(&proto::InView08::bounds);
        take(&proto::InView08::step), take(&proto::InView08::visContents);
    };
    each([&](auto part) {
        for (const auto& r : all.*part) ids.push_back(r.rec.id);
    });
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    std::vector<Bytes> out;
    size_t gone = 0, met = 0;
    do {
        proto::InView08 m;
        m.flags = 0x01;
        m.hasTail = true;
        m.tail = 0;
        const size_t n = std::min(all.neu.size() - gone, kMax);
        m.neu.assign(all.neu.begin() + long(gone), all.neu.begin() + long(gone + n));
        gone += n;
        if (gone == all.neu.size() && met < ids.size()) {
            met = std::min(met + kMax, ids.size());
            const uint32_t last = ids[met - 1];
            each([&](auto part) {
                auto& from = all.*part;
                auto end = std::find_if(from.begin(), from.end(), [&](const auto& r) { return r.rec.id > last; });
                (m.*part).assign(std::make_move_iterator(from.begin()), std::make_move_iterator(end));
                from.erase(from.begin(), end);
            });
        }
        out.push_back(proto::encodeWorld(proto::WorldMsg(std::move(m))));
    } while (gone < all.neu.size() || met < ids.size());
    return out;
}

namespace {

std::vector<OutFrame> coalesceInView(std::vector<OutFrame> frames) {
    constexpr uint16_t kType = 0x0008;
    size_t first = frames.size();
    for (size_t i = 0; i < frames.size(); i++)
        if (frames[i].type == kType) {
            first = i;
            break;
        }
    if (first == frames.size()) return frames;
    std::stable_partition(frames.begin() + long(first), frames.end(),
                          [](const OutFrame& f) { return f.type == kType && isRetraction(f.body); });

    std::vector<size_t> idx;
    for (size_t i = 0; i < frames.size(); i++)
        if (frames[i].type == kType) idx.push_back(i);
    if (idx.size() < 2) return frames;
    proto::InView08 all;
    for (size_t i : idx) {
        proto::WorldMsg wm;
        std::string err;
        if (!proto::decodeWorld(kType, frames[i].body, wm, err)) return frames;
        auto* mp = std::get_if<proto::InView08>(&wm);
        if (!mp || mp->flags != 0x01 || !mp->particles.empty()) return frames;
        if (proto::encodeWorld(wm) != frames[i].body) return frames;
        proto::InView08& m = *mp;
        for (auto& r : m.neu) all.neu.push_back(r);
        for (auto& r : m.pos) all.pos.push_back(r);
        for (auto& r : m.bind) all.bind.push_back(r);
        for (auto& r : m.dir) all.dir.push_back(r);
        for (auto& r : m.appearance) all.appearance.push_back(r);
        for (auto& r : m.pixel) all.pixel.push_back(r);
        for (auto& r : m.bounds) all.bounds.push_back(r);
        for (auto& r : m.step) all.step.push_back(r);
        for (auto& r : m.visContents) all.visContents.push_back(r);
    }
    std::vector<OutFrame> out;
    for (size_t i = 0; i < frames.size(); i++) {
        if (i == idx.back())
            for (Bytes& b : splitInView(std::move(all))) out.push_back({kType, std::move(b)});
        else if (frames[i].type != kType)
            out.push_back(std::move(frames[i]));
    }
    return out;
}

}  // namespace

// Sends what a tick's diff gathered, the object-array updates merged.
void Game::flushHeld(Session& s) {
    std::vector<OutFrame> frames = coalesceInView(std::move(s.held));
    s.held.clear();
    net::Server::Batch batch(server_.get());
    for (const OutFrame& f : frames) sendFrame(s, f.type, f.body);
}

// ---- usr.contents ------------------------------------------------------------------------------------------

// The objs the player's mob holds, as the client is told of them: each is bound (0x000a) to the appearance that
// names its verbs, under the slot the client knows the obj by -- the one of its client.screen entry or its view
// entry if it has one, else a slot of its own. A client finds the verbs of a held obj this way; `set src in usr`
// verbs of an obj held out of sight are in no other place. An obj that leaves the hand for the floor in view is
// announced again by its slot.
void Game::contentsDrive(Session& s) {
    vm::Interp& in = *interp_;
    if (!s.mob.isHeap()) return;
    Atom* ma = in.atomOf(s.mob);
    if (!ma || ma->deleted()) return;
    std::vector<Value> cur;
    if (List* l = in.contentsOf(ma, false))
        for (const Value& v : *l) {
            Atom* a = in.atomOf(v);
            if (a && !a->deleted() && in.atomKindOf(a) == 3) cur.push_back(v);
        }
    if (cur.empty() && s.inv.empty()) return;

    std::vector<Session::InvEnt> next;
    next.reserve(cur.size());
    std::vector<std::pair<uint32_t, uint32_t>> bind;
    std::vector<uint32_t> dropped;
    std::vector<Bytes> apprFrames, kidFrames;
    for (const Value& o : cur) {
        const Session::InvEnt* old = nullptr;
        for (const auto& e : s.inv)
            if (e.key == o.ptr() && e.tag == idWord(o) && !e.gone) old = &e;
        const uint64_t sig = atomSig(o, false);
        if (old && old->sig == sig) {
            next.push_back(*old);
            continue;
        }
        Session::InvEnt e;
        e.key = o.ptr(), e.tag = idWord(o), e.sig = sig;
        bool have = false;
        for (const auto& sc : s.screen)
            if (sc.key == o.ptr() && sc.tag == e.tag) {
                e.slot = sc.slot, e.ref = sc.ver, e.appid = sc.appid, have = true;
                break;
            }
        if (!have)
            for (const ViewEnt& v : s.view)
                if (!v.isMob && v.obj.isHeap() && v.obj.ptr() == o.ptr()) {
                    e.slot = v.slot, e.ref = v.ref, e.appid = v.appid, have = true;
                    break;
                }
        if (!have) {
            Atom* a = in.atomOf(o);
            Session::CreatedId id = objIdFor(a);
            const Look& look = lookOf(o, kLookAtom);
            id.appid = look.appid;
            eachMissing(s, look, [&](Bytes f, bool own) { (own ? apprFrames : kidFrames).push_back(std::move(f)); });
            e.slot = id.slot, e.ref = id.ref, e.appid = id.appid;  // the obj's own ids, kept until it is deleted
        }
        bind.push_back({e.slot, e.appid});
        next.push_back(e);
    }
    // What left the hand: named by its slot once it is in the client's view; forgotten if it never gets there.
    for (auto e : s.inv) {
        bool still = false;
        for (const Value& o : cur)
            if (o.ptr() == e.key && idWord(o) == e.tag) still = true;
        if (still) continue;
        bool seen = false;
        for (const ViewEnt& v : s.view)
            if (!v.isMob && v.obj.isHeap() && v.obj.ptr() == e.key) seen = true;
        if (seen) {
            dropped.push_back(e.slot);
        } else if (++e.gone < 3) {
            next.push_back(e);
        }
    }
    s.inv = std::move(next);
    if (bind.empty() && dropped.empty()) return;
    for (const Bytes& f : kidFrames) sendFrame(s, ft::Appearance, f);
    for (const Bytes& f : apprFrames) sendFrame(s, ft::Appearance, f);
    Bytes b;
    put16(b, uint16_t(dropped.size()));
    for (uint32_t id : dropped) put32(b, id);
    put16(b, uint16_t(bind.size()));
    for (const auto& p : bind) put32(b, p.first), put32(b, p.second);
    put16(b, 0);
    put16(b, 0);
    sendFrame(s, ft::InvDelta, b);
}

void Game::mediaTick(Session& s) {
    imageDrive(s, true);
    imagesSync();  // before a list loses what the client has just been told of
    imagesSettle(s);
    imageDrive(s, false);
    for (auto& r : s.anims)  // a client image's tween follows the image's own update
        if (r.dirty && r.kind == 13) sendRun(s, r);
    animClose(s, 13, true);
    screenDrive(s);
    refreshTurfs(s);
    for (const OutFrame& f : s.afterCells) sendFrame(s, f.type, f.body);
    s.afterCells.clear();
}

}  // namespace within::game
