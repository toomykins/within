// vis_contents: what a client is told when an atom it can see shows other atoms as part of itself.
//
// A holder (an obj or mob in view, a client.screen object, a turf in the window) carries a list of items: an atom
// the client knows by its object slot, or a turf by its flat cell index. An atom the client has no slot for is
// introduced the way a HUD object is, off the map, and torn down when no holder names it any more. A turf holder is
// restated as a cell refresh (0xd8) naming its items; so is a turf a holder names.
#include <algorithm>
#include <tuple>

#include "game.h"

namespace within::game {

namespace {

constexpr uint8_t kItemTurf = kVisItemTurf, kItemObj = 2;
constexpr uint8_t kCellRefreshTurf = 1;

}  // namespace

// The slot a type keeps its vis_contents in, or kNoSlot.
uint16_t Game::visSlotOf(const ObjType* type) {
    auto it = visSlots_.find(type);
    if (it != visSlots_.end()) return it->second;
    const DmString* n = interned("vis_contents");
    uint16_t slot = n ? type->slotOf(n) : ObjType::kNoSlot;
    visSlots_[type] = slot;
    return slot;
}

// What a holder's vis_contents names for this client. Anything the client has no slot for is introduced now.
std::vector<VisItem> Game::visItemsOf(Session& s, const Value& holder, proto::InView08& m,
                                      std::vector<proto::CellRefreshRec>& d8) {
    std::vector<VisItem> out;
    if (!holder.isHeap() || holder.isString() || holder.isList()) return out;
    const List* items = visContents(holder.datum());
    if (!items) return out;
    vm::Interp& in = *interp_;
    for (const Value& e : *items) {
        Atom* a = in.atomOf(e);
        if (!a || a->deleted()) continue;
        int kind = in.atomKindOf(a);
        if (kind == 1) {
            int x = 0, y = 0, z = 0;
            in.coordsOf(a, x, y, z);
            if (x < 1 || y < 1 || z < 1) continue;
            uint32_t idx = uint32_t((z - 1) * in.maxX() * in.maxY() + (y - 1) * in.maxX() + (x - 1));
            out.push_back({kItemTurf, idx});
            if (std::find(s.visRemote.begin(), s.visRemote.end(), idx) == s.visRemote.end()) {
                s.visRemote.push_back(idx);
                visTurfRecord(s, a, m, d8);
            }
            continue;
        }
        if (kind != 3 && kind != 4) continue;
        if (e.identical(s.mob)) {
            out.push_back({kItemObj, uint32_t(s.ms.selfRef)});
            continue;
        }
        bool found = false;
        if (const ViewEnt* v = s.view.find(e.ptr(), [&](const ViewEnt& x) { return e.identical(x.obj); })) {
            out.push_back({kItemObj, v->slot});
            found = true;
        }
        const auto same = [&](const auto& x) { return x.tag == e.ptr()->idKind; };
        if (!found)
            if (const auto* se = s.screen.find(e.ptr(), same)) {
                out.push_back({kItemObj, se->slot});
                found = true;
            }
        if (found) continue;
        Session::VisObj* vo = s.visObjs.find(e.ptr(), same);
        if (!vo) {
            Session::VisObj o;
            o.key = e.ptr(), o.tag = e.ptr()->idKind;
            o.slot = e.ptr()->id() + objSlotShift_;
            o.ver = netidFor(e);
            const Look& look = lookOf(e, kLookAtom);
            o.appid = look.appid;
            sendMissing(s, look);
            o.sig = atomSig(e, false);
            o.isMob = kind == 4;
            int16_t px[4];
            readPixels(e, px);
            proto::InViewRec rec{o.slot, uint16_t(o.ver)};
            m.pos.push_back({rec, 0xffff, 0xffff, 0xffff});
            m.bind.push_back({rec, 0xffff});
            m.dir.push_back({rec, dirOf(e)});
            m.appearance.push_back({rec, o.appid});
            m.pixel.push_back({rec, px[0], px[1], px[2], px[3]});
            s.visObjs.push_back(o);
            knownTo_.emplace(o.key, &s);
            vo = &s.visObjs.back();
            if (kind == 3) chainMeet(s, e, 2, o.slot, uint16_t(o.ver));
        }
        vo->seen = true;
        out.push_back({kItemObj, vo->slot});
    }
    return out;
}

const List* Game::visContents(const Datum* holder) {
    uint16_t slot = visSlotOf(holder->type());
    if (slot == ObjType::kNoSlot) return nullptr;
    const Value& lv = holder->get(slot);
    return lv.isList() && lv.list()->size() ? lv.list() : nullptr;
}

// A turf restated for the clients that see it as a holder or as an item: its appearance and its items. Cleared
// when it holds nothing and no holder names it.
void Game::visTurfRecord(Session& s, Atom* t, proto::InView08& m, std::vector<proto::CellRefreshRec>& d8) {
    vm::Interp& in = *interp_;
    int x = 0, y = 0, z = 0;
    in.coordsOf(t, x, y, z);
    uint32_t idx = uint32_t((z - 1) * in.maxX() * in.maxY() + (y - 1) * in.maxX() + (x - 1));
    proto::CellRefreshRec r;
    r.tag = kCellRefreshTurf;
    r.x = uint16_t(x - 1), r.y = uint16_t(y - 1), r.z = uint16_t(z - 1);
    r.ref = 0;
    std::vector<VisItem> items = visItemsOf(s, Value::of(t), m, d8);
    if (s.visTurfItems.insert_or_assign(idx, Session::VisTurf{items, turfSig(t)}).second) s.visTurfCells.clear();
    s.visTurfNamesKnown = false;
    bool named = std::find(s.visRemote.begin(), s.visRemote.end(), idx) != s.visRemote.end();
    r.appid = 0xffff;
    if (!items.empty() || named) {
        std::vector<Bytes> kids;
        OvSink sink = sinkFor(s, kids);
        Bytes body = turfLiveBody(s, t, &sink);
        Bytes content(body.begin() + 4, body.end());
        uint32_t appid = appr_.alloc(content);
        for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(appid >> (8 * i));
        for (const Bytes& k : kids) sendFrame(s, ft::Appearance, k);
        if (!appr_.wasSent(s.apprKey(), appid)) sendFrame(s, ft::Appearance, body);
        appr_.markSent(s.apprKey(), appid);
        r.appid = appid;
    }
    for (const auto& it : items) r.contents.push_back({it.type, it.value});
    d8.push_back(std::move(r));
}

// The record that takes a turf's appearance and items away from the client.
static proto::CellRefreshRec forgetTurf(const vm::Interp& in, uint32_t idx) {
    proto::CellRefreshRec r;
    const uint32_t w = uint32_t(in.maxX()), layer = w * uint32_t(in.maxY());
    r.tag = kCellRefreshTurf;
    r.x = uint16_t(idx % w), r.y = uint16_t(idx % layer / w), r.z = uint16_t(idx / layer);
    r.appid = 0xffff;
    return r;
}

// Whether the window has the turf at this flat cell.
static bool inWindow(const Session::Win& win, const vm::Interp& in, uint32_t idx) {
    const int w = in.maxX(), h = in.maxY();
    const int x = int(idx) % w, y = int(idx) / w % h, z = int(idx) / (w * h) + 1;
    return win.set && z == win.z && x >= win.x0 && y >= win.y0 && x < win.x0 + win.sx && y < win.y0 + win.sy;
}

// A new window: the turfs in it that show something, whether or not they changed since, and those left behind. False
// when the window is the one it was.
bool Game::visWindow(Session& s, proto::InView08& m, std::vector<proto::CellRefreshRec>& d8) {
    if (s.win == s.visWin) return false;
    s.visWin = s.win;
    vm::Interp& in = *interp_;
    const int w = in.maxX(), h = in.maxY();
    for (auto it = s.visTurfItems.begin(); it != s.visTurfItems.end();) {
        if (inWindow(s.win, in, it->first) ||
            std::find(s.visRemote.begin(), s.visRemote.end(), it->first) != s.visRemote.end()) {
            ++it;
            continue;
        }
        if (!it->second.items.empty()) d8.push_back(forgetTurf(in, it->first));
        it = s.visTurfItems.erase(it);
        s.visTurfCells.clear();
        s.visTurfNamesKnown = false;
    }
    for (int y = std::max(s.win.y0, 0); y < std::min(s.win.y0 + s.win.sy, h); y++)
        for (int x = std::max(s.win.x0, 0); x < std::min(s.win.x0 + s.win.sx, w); x++) {
            Atom* t = in.turfAt(x + 1, y + 1, s.win.z);
            const uint32_t cell = uint32_t(((s.win.z - 1) * h + y) * w + x);
            if (!t || !holdsVis(t) || s.visTurfItems.count(cell)) continue;
            if (std::find(s.visTurfPending.begin(), s.visTurfPending.end(), cell) == s.visTurfPending.end())
                visTurfRecord(s, t, m, d8);
        }
    return true;
}

// The turfs that no holder names any more: the client keeps one that shows something and is in its window. Returns
// whether it loses one that did show something.
bool Game::visForgetTurfs(Session& s, std::vector<proto::CellRefreshRec>& d8) {
    if (s.visRemote.empty()) return false;
    bool lost = false;
    std::unordered_set<uint32_t> named;
    auto take = [&](const std::vector<VisItem>& items) {
        for (const auto& it : items)
            if (it.type == kItemTurf) named.insert(it.value);
    };
    for (const ViewEnt& e : s.view) take(e.vis);
    for (const auto& e : s.screen) take(e.vis);
    for (const auto& o : s.visObjs) take(o.vis);
    for (const auto& kv : s.visTurfItems) take(kv.second.items);
    std::erase_if(s.visRemote, [&](uint32_t idx) {
        if (named.count(idx)) return false;
        auto it = s.visTurfItems.find(idx);
        const bool shows = it != s.visTurfItems.end() && !it->second.items.empty();
        if (it != s.visTurfItems.end() && (!shows || !inWindow(s.win, *interp_, idx))) {
            s.visTurfItems.erase(it);
            s.visTurfCells.clear();
            if (shows) lost = true, s.visTurfNamesKnown = false;
        }
        if (!s.visTurfItems.count(idx)) d8.push_back(forgetTurf(*interp_, idx));
        return true;
    });
    return lost;
}

// Marks the objects that a holder shows, itself or by way of what it shows, as the client was told.
void Game::visNamed(Session& s) {
    std::unordered_set<uint32_t> named;
    auto take = [&](const std::vector<VisItem>& items) {
        for (const auto& it : items)
            if (it.type == kItemObj) named.insert(it.value);
    };
    for (const ViewEnt& e : s.view) take(e.vis);
    for (const auto& e : s.screen) take(e.vis);
    for (const auto& kv : s.visTurfItems) take(kv.second.items);
    for (auto& o : s.visObjs) o.seen = false;
    for (bool more = true; more;) {
        more = false;
        for (auto& o : s.visObjs)
            if (!o.seen && named.count(o.slot)) o.seen = more = true, take(o.vis);
    }
}

// The looks and areas of turfs a holder names, or named until now, on any level.
void Game::visRestateTurfs(Session& s, const std::vector<uint32_t>& cells) {
    const uint32_t w = uint32_t(interp_->maxX()), h = uint32_t(interp_->maxY());
    std::vector<CellLook> looks;
    std::set<uint32_t> areas;
    for (uint32_t idx : cells) {
        const int x = int(idx % w) + 1, y = int(idx / w % h) + 1, z = int(idx / (w * h)) + 1;
        Atom* t = interp_->turfAt(x, y, z);
        if (!t) continue;
        const uint32_t area = t->loc ? t->loc->id() : 0;
        looks.push_back({idx, turfRowAppid(s, t, x, y, z), area});
        areas.insert(area);
    }
    if (looks.empty()) return;
    std::vector<Bytes> appr;
    const AreaBinds binds = bindAreas(s, areas, appr);
    for (const Bytes& b : appr) sendFrame(s, ft::Appearance, b);
    sendCells(s, looks, binds);
}

// The vis_contents changes of a tick: object holders against what the client was told, turf holders whose cell
// changed, and the objects no holder names any more.
void Game::visDrive(Session& s) {
    if (s.view.empty() && s.screen.empty() && s.visObjs.empty() && s.visTurfPending.empty() && s.visRemote.empty() &&
        s.win == s.visWin)
        return;
    proto::InView08 m;
    std::vector<proto::CellRefreshRec> d8;
    // The turfs to restate: those of a list that is replaced, and those that changed out of the window.
    std::vector<uint32_t> restate;
    for (auto& o : s.visObjs) o.seen = false;
    auto holder = [&](const Value& obj, uint32_t slot, uint16_t ref, std::vector<VisItem>& sent) {
        if (sent.empty() && !holdsVis(interp_->atomOf(obj))) return;
        std::vector<VisItem> now = visItemsOf(s, obj, m, d8);
        if (now == sent) return;
        for (const auto& it : sent)
            if (it.type == kItemTurf) restate.push_back(it.value);
        sent = now;
        proto::InViewVisContents vc;
        vc.rec = {slot, ref};
        for (const auto& it : now) vc.items.push_back({it.type, it.value});
        m.visContents.push_back(std::move(vc));
    };
    for (ViewEnt& e : s.view)
        if (e.holds || !e.vis.empty()) holder(e.obj, e.slot, e.ref, e.vis);
    // client.screen objects hold vis_contents too.
    for (auto& e : s.screen)
        if (const Value obj = liveKey(e); !obj.isNull()) holder(obj, e.slot, e.ver, e.vis);
    for (uint32_t cell : s.visTurfPending)
        if (Atom* t = turfOfCell(cell); t && !t->deleted()) visTurfRecord(s, t, m, d8);
    s.visTurfPending.clear();
    // refreshTurfs() watches neither the turfs out of the window nor, in the tick it moves, those that it comes to.
    auto changed = [&](uint32_t idx) {
        auto it = s.visTurfItems.find(idx);
        Atom* t = turfOfCell(idx);
        return it != s.visTurfItems.end() && t && it->second.sig != turfSig(t);
    };
    bool ahead = false;
    const bool windowed = visWindow(s, m, d8);
    if (windowed) {
        std::vector<uint32_t> cells;
        for (const auto& kv : s.visTurfItems)
            if (inWindow(s.win, *interp_, kv.first)) cells.push_back(kv.first);
        for (uint32_t idx : cells) {
            if (!changed(idx)) continue;
            ahead = true;
            restate.push_back(idx);
            for (const auto& it : s.visTurfItems[idx].items)
                if (it.type == kItemTurf) restate.push_back(it.value);
            visTurfRecord(s, turfOfCell(idx), m, d8);
        }
    }
    for (uint32_t idx : std::vector<uint32_t>(s.visRemote))
        if (!inWindow(s.win, *interp_, idx) && changed(idx)) {
            ahead |= windowed;
            restate.push_back(idx);
            visTurfRecord(s, turfOfCell(idx), m, d8);
        }
    // Objects a turf holder names stay named while it holds them.
    if (!s.visObjs.empty()) {
        if (!s.visTurfNamesKnown) {
            s.visTurfNames.clear();
            for (const auto& kv : s.visTurfItems)
                for (const auto& it : kv.second.items)
                    if (it.type == kItemObj) s.visTurfNames.insert(it.value);
            s.visTurfNamesKnown = true;
        }
        if (!s.visTurfNames.empty())
            for (auto& o : s.visObjs)
                if (s.visTurfNames.count(o.slot)) o.seen = true;
    }
    // What they show in turn, to any depth. An item may be one introduced before its holder, so this goes on until a
    // pass finds nothing new.
    std::vector<bool> walked;
    for (bool more = true; more;) {
        more = false;
        for (size_t i = 0; i < s.visObjs.size(); i++) {
            walked.resize(s.visObjs.size(), false);
            if (!s.visObjs[i].seen || walked[i]) continue;
            walked[i] = more = true;
            const Value key = liveKey(s.visObjs[i]);
            if (key.isNull()) continue;
            std::vector<VisItem> vis = s.visObjs[i].vis;
            holder(key, s.visObjs[i].slot, uint16_t(s.visObjs[i].ver), vis);
            s.visObjs[i].vis = std::move(vis);
        }
    }
    // What an object a holder showed now looks like.
    for (auto& o : s.visObjs) {
        if (!o.seen) continue;
        const Value ov = liveKey(o);
        Atom* a = interp_->atomOf(ov);
        if (!a || a->deleted()) continue;
        uint64_t sg = atomSig(ov, false);
        if (sg == o.sig) continue;
        o.sig = sg;
        const Look& look = lookOf(ov, kLookAtom);
        const uint32_t appid = look.appid;
        sendMissing(s, look);
        o.appid = appid;
        m.appearance.push_back({{o.slot, uint16_t(o.ver)}, appid});
    }
    std::vector<proto::CellRefreshRec> dropped;
    for (bool more = true; more;) {
        // Torn down: named by no one.
        for (size_t i = 0; i < s.visObjs.size();) {
            auto& o = s.visObjs[i];
            bool named = o.seen;
            if (!named)
                for (const ViewEnt& e : s.view)
                    for (const auto& it : e.vis)
                        if (it.type == kItemObj && it.value == o.slot) named = true;
            if (!named)
                for (const auto& e : s.screen)
                    for (const auto& it : e.vis)
                        if (it.type == kItemObj && it.value == o.slot) named = true;
            if (named) {
                i++;
                continue;
            }
            m.neu.push_back({o.slot, uint16_t(o.ver)});
            knownLose(o.key, s);
            s.visObjs.erase(s.visObjs.begin() + long(i));
        }
        more = visForgetTurfs(s, dropped);
        if (more) visNamed(s);
    }
    d8.insert(d8.end(), dropped.begin(), dropped.end());
    auto cell = [](const proto::CellRefreshRec& r) { return std::tuple(r.z, r.y, r.x); };
    std::stable_sort(d8.begin(), d8.end(), [&](const auto& a, const auto& b) { return cell(a) < cell(b); });
    auto last = std::unique(d8.rbegin(), d8.rend(), [&](const auto& a, const auto& b) { return cell(a) == cell(b); });
    d8.erase(d8.begin(), last.base());
    if (!restate.empty()) {
        std::sort(restate.begin(), restate.end());
        restate.erase(std::unique(restate.begin(), restate.end()), restate.end());
        const size_t from = s.held.size();
        visRestateTurfs(s, restate);
        // With a new window the cells go before the object update, unless an appearance follows that they may need.
        size_t at = from;
        while (ahead && at > 0 && s.held[at - 1].type != ft::Appearance)
            if (s.held[--at].type == ft::InView) {
                std::rotate(s.held.begin() + long(at), s.held.begin() + long(from), s.held.end());
                break;
            }
    }
    if (!m.neu.empty() || !m.pos.empty() || !m.visContents.empty() || !m.appearance.empty())
        for (const Bytes& b : splitInView(std::move(m))) sendFrame(s, ft::InView, b);
    if (!d8.empty()) sendFrame(s, 0x00d8, proto::encodeWorld(proto::WorldMsg(proto::CellRefresh{d8})));
}

}  // namespace within::game
