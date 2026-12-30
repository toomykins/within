// The info panel: what Stat() put on statpanel()/stat() becomes the 0x006a tab list, selected tab and row deltas.
#include <algorithm>
#include <cstring>

#include "game.h"

namespace within::game {

namespace {

constexpr auto kStatEvery = std::chrono::milliseconds(1000);
constexpr uint8_t kNull = 0x00, kTurf = 0x01, kObj = 0x02, kMob = 0x03, kArea = 0x04, kText = 0x06, kList = 0x0f,
                  kNum = 0x2a;

void cstr(Bytes& b, const std::string& s) {
    b.insert(b.end(), s.begin(), s.end());
    b.push_back(0);
}

}  // namespace

// One value as the panel draws it. An atom the client can name goes as a reference, anything else as its text.
void Game::statValue(Session& s, const Value& v, Bytes& out, int depth) {
    vm::Interp& in = *interp_;
    if (v.isNull()) {
        out.push_back(kNull);
    } else if (v.isNumber()) {
        float f = v.num();
        uint32_t bits;
        std::memcpy(&bits, &f, 4);
        out.push_back(kNum);
        put32(out, bits);
    } else if (v.isString()) {
        out.push_back(kText);
        cstr(out, std::string(v.str()->view()));
    } else if (v.isList() && depth < 8) {
        const List* l = v.list();
        out.push_back(kList);
        put16(out, uint16_t(l->size()));
        for (uint32_t i = 0; i < l->size(); i++) statValue(s, l->at(i), out, depth + 1);
    } else if (Atom* a = in.atomOf(v)) {
        int kind = in.atomKindOf(a);
        if (kind == 1) {
            int x = 0, y = 0, z = 1;
            in.coordsOf(a, x, y, z);
            out.push_back(kTurf);
            put32(out, uint32_t((std::max(z, 1) - 1) * in.maxX() * in.maxY() + (y - 1) * in.maxX() + (x - 1)));
            // The row names the turf's own appearance, as the map cell carries it: the client draws the icon and the name
            // from it, and a turf that is not appearance 0 would read as whatever 0 is.
            put32(out, a->deleted() ? 0 : turfRowAppid(s, a, x, y, z));
            return;
        }
        if (v.identical(s.mob)) {
            out.push_back(kMob);
            put32(out, uint32_t(s.ms.selfRef));
            put16(out, s.ms.selfNetid);
            put32(out, s.ms.wireAppid);
            return;
        }
        if (kind == 3 || kind == 4) {
            for (const ViewEnt& e : s.view) {
                if (!e.obj.identical(v)) continue;
                out.push_back(e.isMob ? kMob : kObj);
                put32(out, e.slot);
                put16(out, e.ref);
                put32(out, e.appid);
                return;
            }
        }
        // Anything else is named too, wherever it is: carried, in a bag, on the screen, off the map.
        if (a->deleted()) {
            out.push_back(kNull);
            return;
        }
        const uint32_t appid = rowAppid(s, v);
        uint32_t ref = a->id();
        uint16_t key = 0;
        if (kind == 3) {
            const Session::CreatedId id = objIdFor(a);
            ref = id.slot, key = id.ref;
        } else if (kind == 4) {
            ref = uint32_t(mobOrdFor(v)), key = netidFor(v);
        }
        const uint8_t tag = kind == 3 ? kObj : kind == 4 ? kMob : kArea;
        out.push_back(tag);
        put32(out, ref);
        if (kind != 2) put16(out, key);
        put32(out, appid);
        if (s.stat.named.size() > 4096) s.stat.named.clear();
        s.stat.named[uint64_t(tag) << 32 | ref] = {a->id(), key};
    } else if (v.isHeap() ? !isType(v, "/icon") && in.typeOf(v) != in.prog.vectorType
                          : in.prog.resourceOf(v) == nullptr && v.tag() != Tag(0x27)) {
        out.push_back(kNull);  // a datum, an image, the world, a type path: a row has no way to show it
    } else {
        out.push_back(kText);
        cstr(out, in.toText(v));
    }
}

// The appearance a row names an atom out of view by: the one the client knows it under while that is what it looks
// like, else its look as it is now, sent ahead of the row.
uint32_t Game::rowAppid(Session& s, const Value& v) {
    vm::Interp& in = *interp_;
    Atom* a = in.atomOf(v);
    const int kind = in.atomKindOf(a);
    const uint64_t sig = atomSig(v, false);
    for (const auto& e : s.inv)
        if (e.key == v.ptr() && e.tag == v.ptr()->idKind && e.sig == sig && !e.gone) return e.appid;
    for (const auto& e : s.screen)
        if (e.key == v.ptr() && e.tag == v.ptr()->idKind) return e.appid;
    std::vector<Bytes> kids;
    OvSink sink = sinkFor(s, kids);
    Bytes body = kind == 2 ? areaAppearance(0, &sink, a)
                           : movableFlyweight(0, in.prog.types[a->vmFlags]->path, kind == 4, v, &sink);
    const uint32_t appid = appr_.alloc(Bytes(body.begin() + 4, body.end()));
    for (int i = 0; i < 4; i++) body[size_t(i)] = uint8_t(appid >> (8 * i));
    for (const Bytes& k : kids) sendFrame(s, ft::Appearance, k);
    if (!appr_.wasSent(s.apprKey(), appid)) sendFrame(s, ft::Appearance, body);
    appr_.markSent(s.apprKey(), appid);
    return appid;
}

// The atom out of view that a row named to this client by these ids, if it still is that one.
Value Game::rowAtom(Session& s, uint8_t kind, uint32_t ref) {
    auto it = s.stat.named.find(uint64_t(kind) << 32 | ref);
    if (it == s.stat.named.end()) return Value();
    const auto [id, key] = it->second;
    HeapObject* o = heap_.byId(kind == kObj ? Tag::Obj : kind == kMob ? Tag::Mob : Tag::Area, id);
    if (!o) return Value();
    Value v = Value::of(o);
    Atom* a = interp_->atomOf(v);
    if (!a || a->deleted()) return Value();
    if (key != (kind == kObj ? objIdFor(a).ref : kind == kMob ? netidFor(v) : uint16_t(0))) return Value();
    return v;
}

// Starts the client's Stat() (or the mob's, when the world has no override: the base `/client/Stat()` is what runs
// it) with `selected` as the tab the client is looking at, leaving what it puts on the panels in the interpreter's
// capture. A Stat() that sleeps carries on in later ticks with the capture
// still open; the run is then in flight and false is returned, and statDrive takes the result when it finishes.
bool Game::statStart(Session& s, const std::string& selected) {
    vm::Interp& in = *interp_;
    in.stat.clear();
    in.stat.selected = selected;
    in.stat.running = true;
    in.stat.owner = nullptr;
    in.stat.claim = true;
    in.lastSlept = nullptr;
    if (const DmString* nm = heap_.strings().find("Stat")) {
        vm::ProcInfo* p = nullptr;
        Value src = s.mob;
        if (s.client.isHeap()) {
            int ct = in.typeOf(s.client);
            if (ct >= 0 && (p = in.prog.findProc(ct, nm))) src = s.client;
        }
        if (!p) {
            int mt = in.typeOf(s.mob);
            if (mt >= 0) p = in.prog.findProc(mt, nm);
        }
        if (p) in.callFromNative(p, src, {}, s.mob);
    }
    in.stat.claim = false;
    if (in.lastSlept && !in.lastSlept->finished) {
        uint64_t gen = ++statGen_;
        statFlight_ = {s.id, true, false, tick_, selected, gen};
        in.onFinish(in.lastSlept, [this, gen](Value) {
            if (!statFlight_.pending || statFlight_.gen != gen) return;
            statFlight_.finished = true;
            interp_->stat.running = false;
        });
        in.lastSlept = nullptr;
        return false;
    }
    in.stat.running = false;
    return true;
}

// Gives up the run in flight: its capture is closed and its finish does nothing.
void Game::statDrop() {
    statGen_++;
    statFlight_ = {};
    interp_->stat.running = false;
    interp_->stat.owner = nullptr;
    interp_->stat.clear();
}

// The login splice: the binding the session is sent first, with the tab list and the selected tab's rows in it.
Bytes Game::statSplice(Session& s, const Bytes& base) {
    Session::StatState& st = s.stat;
    st.seeded = true;
    if (base.size() != 26 || !s.mob.isHeap() || statFlight_.pending) return base;
    bool done = statStart(s, "");
    vm::Interp& in = *interp_;
    if (!done) return base;  // the first rows follow in their own frame
    if (in.stat.panels.empty()) {
        in.stat.clear();
        return base;
    }
    Bytes b;
    b.push_back(0x0f);
    b.push_back(base[1]);
    b.insert(b.end(), base.begin() + 2, base.begin() + 13);
    put16(b, uint16_t(in.stat.panels.size()));
    st.tabs.clear();
    for (const auto& p : in.stat.panels) {
        cstr(b, p.name);
        st.tabs.push_back(p.name);
    }
    put16(b, 0);
    b.insert(b.end(), base.begin() + 13, base.begin() + 22);
    st.active = in.stat.panels[0].name;
    st.rows.clear();
    st.lists.clear();
    put16(b, uint16_t(in.stat.panels[0].rows.size()));
    uint16_t ord = 0;
    for (const auto& r : in.stat.panels[0].rows) {
        Bytes row;
        cstr(row, r.label);
        statValue(s, r.value, row, 0);
        b.insert(b.end(), row.begin(), row.end());
        put16(b, ord++);
        st.rows.push_back(std::move(row));
        st.lists.push_back(r.value.isList() ? r.value : Value());
    }
    put16(b, 0);
    in.stat.clear();
    st.token = 1;
    st.next = std::chrono::steady_clock::now() + kStatEvery;
    return b;
}

// What the client reports when the player picks a tab. The rows it held for the old tab are gone on its side, so the
// next run sends the new tab whole.
void Game::onStatTab(Session& s, const proto::StatTabSelect& m) {
    Session::StatState& st = s.stat;
    st.selName = m.name;
    st.selIdx = m.index;
    st.token = m.token;
    st.switched = true;
    st.dueNow = true;
}

// The binding of a mob the client has just been given. Once the info panel is running the frame is held for
// statDrive, which runs the new mob's Stat() at once and sends the binding with the panel started over, as one frame.
void Game::sendMobBind(Session& s, const Bytes& body) {
    Session::StatState& st = s.stat;
    if (st.seeded && s.sent6A) {
        if (statFlight_.pending && statFlight_.sess == s.id)
            statDrop();  // the old mob's run is not the new mob's panel
        st.pendingBind = body;
        st.reset = true;
        st.dueNow = true;
        return;
    }
    sendFrame(s, ft::StatBind, body);
}

// Re-runs Stat() on its timer, or at once after a tab pick or a change of mob, and sends what changed.
void Game::statDrive(Session& s) {
    Bytes bind = std::move(s.stat.pendingBind);
    s.stat.pendingBind.clear();
    statDriveRun(s, bind);
    if (bind.empty()) return;
    // The new mob's Stat() is still sleeping: its rows and the binding go out as one frame when it returns.
    if (statFlight_.pending && statFlight_.sess == s.id && s.stat.reset) {
        s.stat.pendingBind = std::move(bind);
        return;
    }
    sendFrame(s, ft::StatBind, bind);  // the run did not take it: the plain binding goes out
}

// `bind` is a held mob binding; the run that sends the new mob's panel takes it (and empties it).
void Game::statDriveRun(Session& s, Bytes& bind) {
    Session::StatState& st = s.stat;
    if (!st.seeded || !s.sent6A || !s.mob.isHeap()) return;
    vm::Interp& in = *interp_;
    std::string sel;
    if (statFlight_.pending) {
        if (statFlight_.sess != s.id) return;  // another session's run is open in the capture
        if (!statFlight_.finished) {
            if (tick_ - statFlight_.start > 600) statDrop();  // a Stat() that never returns
            return;
        }
        sel = statFlight_.selected;
        statFlight_ = {};
    } else {
        auto now = std::chrono::steady_clock::now();
        if (!st.dueNow && now < st.next) return;
        st.dueNow = false;
        st.next = now + kStatEvery;
        sel = st.selName;
        if (!statStart(s, sel)) return;
    }
    int active = -1;
    bool clientTab = false, pick = st.switched;
    auto find = [&](const std::string& n) {
        for (size_t i = 0; i < in.stat.panels.size(); i++)
            if (in.stat.panels[i].name == n) return int(i);
        return -1;
    };
    if (sel.empty()) {
        active = in.stat.panels.empty() ? -1 : 0;
    } else {
        active = find(sel);
        if (active < 0) {
            if (st.selIdx >= in.stat.panels.size()) {
                clientTab = true;  // one of the client's own tabs: it has no rows to send
            } else {
                st.selName.clear();  // the tab went away: back to the first, on the next run
                st.dueNow = true;
                in.stat.clear();
                return;
            }
        }
    }

    const bool reset = st.reset && !in.stat.panels.empty();
    if (reset) pick = true;
    std::vector<std::string> tabs;
    for (const auto& p : in.stat.panels) tabs.push_back(p.name);
    std::string activeName = clientTab     ? "\x01" + sel
                             : active >= 0 ? in.stat.panels[size_t(active)].name
                                           : std::string();
    if (activeName != st.active) pick = true;

    std::vector<Bytes> rows;
    std::vector<Value> lists;
    if (active >= 0) {
        for (const auto& r : in.stat.panels[size_t(active)].rows) {
            Bytes row;
            cstr(row, r.label);
            statValue(s, r.value, row, 0);
            rows.push_back(std::move(row));
            lists.push_back(r.value.isList() ? r.value : Value());
        }
    }
    in.stat.clear();

    if (pick) st.rows.clear(), st.lists.clear();
    Bytes body;
    uint8_t flags = 0;
    if (tabs != st.tabs || reset) flags |= 0x02;
    if (pick) flags |= 0x04;
    const bool withMob = reset && bind.size() >= 13;
    if (withMob) flags |= 0x01;
    std::vector<uint16_t> changed, clears, ords;
    // What the client holds as the frame is applied. Each row of the new panel is matched against the rows it holds, in
    // order: a row with a name takes the old row at its own index when that has its name (wherever the rows before it
    // have put it), a row without one only the held row right after the row before it, and any row that finds no match
    // goes in right there (over an unmatched row of its name that is there).
    {
        struct Held {
            std::string name;
            int old;  // the index in the previous panel, or -1 for a row this frame sent
            int neu;  // the index in the new panel it stands for, or -1
        };
        auto nameOf = [](const Bytes& r) { return std::string(r.begin(), std::find(r.begin(), r.end(), uint8_t(0))); };
        std::vector<Held> held;
        for (size_t i = 0; i < st.rows.size(); i++) held.push_back({nameOf(st.rows[i]), int(i), -1});
        auto heldAt = [&](auto pred) {
            for (size_t j = 0; j < held.size(); j++)
                if (pred(held[j])) return int(j);
            return -1;
        };
        for (size_t i = 0; i < rows.size(); i++) {
            const std::string nm = nameOf(rows[i]);
            const int prev = i == 0 ? -1 : heldAt([&](const Held& h) { return h.neu == int(i) - 1; });
            const size_t next = size_t(prev + 1);
            int at = -1;
            if (!nm.empty() && i < st.rows.size() && nameOf(st.rows[i]) == nm)
                at = heldAt([&](const Held& h) { return h.old == int(i) && h.neu < 0; });
            else if (next < held.size() && held[next].neu < 0 && held[next].name == nm &&
                     (held[next].old >= 0 || !nm.empty()))
                at = int(next);
            if (at >= 0) {
                const int old = held[size_t(at)].old;
                const bool same = old >= 0 && (lists[i].isNull() ? st.rows[size_t(old)] == rows[i]
                                                                 : lists[i].identical(st.lists[size_t(old)]));
                if (same) {
                    held[size_t(at)].neu = int(i);
                    continue;
                }
                changed.push_back(uint16_t(i));
                ords.push_back(uint16_t(at));
                held[size_t(at)] = {nm, -1, int(i)};
            } else {
                changed.push_back(uint16_t(i));
                ords.push_back(uint16_t(next));
                held.insert(held.begin() + long(next), Held{nm, -1, int(i)});
            }
        }
        for (size_t j = held.size(); j-- > 0;)
            if (held[j].old >= 0 && held[j].neu < 0) clears.push_back(uint16_t(j));
    }

    if (flags || !changed.empty() || !clears.empty()) {
        body.push_back(flags);
        body.push_back(st.token);
        if (withMob) {
            body.insert(body.end(), bind.begin() + 2, bind.begin() + 13);  // the mob, as the binding names it
            bind.clear();
        }
        if (flags & 0x02) {
            put16(body, uint16_t(tabs.size()));
            for (const auto& t : tabs) cstr(body, t);
        }
        if (flags & 0x04) put16(body, clientTab ? uint16_t(st.selIdx) : uint16_t(std::max(active, 0)));
        put16(body, uint16_t(changed.size()));
        for (size_t k = 0; k < changed.size(); k++) {
            const Bytes& r = rows[changed[k]];
            body.insert(body.end(), r.begin(), r.end());
            put16(body, ords[k]);
        }
        put16(body, uint16_t(clears.size()));
        for (uint16_t c : clears) put16(body, c);
        sendFrame(s, ft::StatBind, body);
    }
    st.tabs = std::move(tabs);
    st.rows = std::move(rows);
    st.lists = std::move(lists);
    st.active = activeName;
    st.switched = false;
    st.reset = false;
}

}  // namespace within::game
