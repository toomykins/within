#include <utility>

#include "host.h"
#include "ops.h"

namespace within::vm {

static void setVar(Interp& in, const Value& obj, const char* name, Value v) {
    Datum* d = obj.datum();
    uint16_t s = d->type()->slotOf(in.heap.strings().find(name));
    if (s != ObjType::kNoSlot) d->set(s, std::move(v));
}
static Value getVar(Interp& in, const Value& obj, const char* name) {
    Datum* d = obj.datum();
    uint16_t s = d->type()->slotOf(in.heap.strings().find(name));
    return s == ObjType::kNoSlot ? Value() : d->get(s);
}

static void callIfAny(Interp& in, const Value& recv, const char* name, Value usr) {
    int t = in.typeOf(recv);
    const DmString* n = in.heap.strings().find(name);
    ProcInfo* p = t >= 0 && n ? in.prog.findProc(t, n) : nullptr;
    if (p) in.callFromNative(p, recv, {}, std::move(usr));
}

// The mob's Login(); a mob with none gets the default, which places it.
static void loginMob(Interp& in, const Value& mob) {
    int t = in.typeOf(mob);
    const DmString* n = in.heap.strings().find("Login");
    ProcInfo* p = t >= 0 && n ? in.prog.findProc(t, n) : nullptr;
    if (p)
        in.callFromNative(p, mob, {}, mob);
    else
        in.defaultLogin(in.atomOf(mob));
}

// Where the camera stands along one axis, for a view of `span` tiles on a map of `max`: over the middle when the view
// covers the axis, else on the eye's tile, which `edge` keeps far enough in for the view to stay on the map.
static int cameraTile(int at, int span, int max, bool edge) {
    if (span >= max) return max / 2 + 1;
    return edge ? std::clamp(at, span / 2 + 1, max - (span - 1 - span / 2)) : at;
}

bool Interp::clientDerivedVar(const Value& client, std::string_view n, Value& out) {
    bool bx = n == "bound_x", by = n == "bound_y", bw = n == "bound_width", bh = n == "bound_height",
         all = n == "bounds";
    const bool virtualEye = n == "virtual_eye";
    if (!(bx || by || bw || bh || all || virtualEye)) return false;
    out = virtualEye ? getVar(*this, client, "eye") : Value();
    Atom* eye = atomOf(getVar(*this, client, "eye"));
    Atom* turf = eye;
    while (turf && turf->tag() != Tag::Turf) turf = turf->loc;
    if (!turf) return true;
    int x, y, z;
    coordsOf(turf, x, y, z);
    if (z <= 0) return true;
    int w = 0, h = 0;
    Value view = getVar(*this, client, "view");
    if (view.isNull()) view = worldVar(prog.nm.view);
    if (view.isNumber()) {
        w = h = 2 * std::max(0, int(view.num())) + 1;
    } else if (view.isString()) {
        std::string s(view.str()->view());
        size_t i = s.find_first_of("xX");
        if (i != std::string::npos) {
            w = std::atoi(s.substr(0, i).c_str());
            h = std::atoi(s.substr(i + 1).c_str());
        }
    }
    if (w <= 0 || h <= 0) w = h = 11;
    const Value perspective = getVar(*this, client, "perspective");
    const bool edge = perspective.isNumber() && (int(perspective.num()) & 2);
    const int cx = cameraTile(x, w, maxX_, edge), cy = cameraTile(y, h, maxY_, edge);
    if (cx != x || cy != y) {
        if (virtualEye) {
            Atom* t = turfAt(cx, cy, z);
            out = t ? Value::of(t) : out;
            return true;
        }
        x = cx, y = cy, eye = turf;
    } else if (virtualEye) {
        return true;
    }
    auto numVar = [&](Atom* a, const char* name) {
        const DmString* s = heap.strings().find(name);
        uint16_t sl = s ? a->type()->slotOf(s) : ObjType::kNoSlot;
        return sl != ObjType::kNoSlot && a->get(sl).isNumber() ? double(a->get(sl).num()) : 0.0;
    };
    auto clientNum = [&](const char* name) {
        Value v = getVar(*this, client, name);
        return v.isNumber() ? double(v.num()) : 0.0;
    };
    int isz = iconSize();
    double stepX = 0, stepY = 0;
    if (eye != turf && eye->loc == turf) {
        stepX = numVar(eye, "step_x");
        stepY = numVar(eye, "step_y");
    }
    const double left = w >= maxX_ ? (maxX_ - w) / 2.0 : x - 1 - w / 2;
    const double low = h >= maxY_ ? (maxY_ - h) / 2.0 : y - 1 - h / 2;
    double px = left * isz + 1 + stepX + clientNum("pixel_x") + clientNum("pixel_w");
    double py = low * isz + 1 + stepY + clientNum("pixel_y") + clientNum("pixel_z");
    if (all) {
        out = heap.newList();
        for (double d : {px, py, double(w * isz), double(h * isz), double(z)}) out.list()->append(num(d));
    } else {
        out = num(bx ? px : by ? py : bw ? double(w * isz) : double(h * isz));
    }
    return true;
}

// client.mob = mob: the old mob loses the client (Logout), the new one gains it (Login).
Status Interp::setClientMob(const Value& client, Value mob) {
    Value old = getVar(*this, client, "mob");
    if (old.bits() == mob.bits()) return Status::Ok;
    if (old.isHeap()) {
        setVar(*this, old, "client", Value());
        setVar(*this, old, "key", Value());
        setVar(*this, old, "ckey", Value());
    }
    setVar(*this, client, "mob", mob);
    // The first mob a client gets is its eye too; later changes of mob leave the eye where it was, even null.
    if (old.isNull() && mob.isHeap() && getVar(*this, client, "eye").isNull()) setVar(*this, client, "eye", mob);
    setVar(*this, client, "statobj", mob);  // statobj follows every change of mob
    if (old.isHeap()) callIfAny(*this, old, "Logout", old);
    if (mob.isHeap()) {
        setVar(*this, mob, "client", client);
        setVar(*this, mob, "key", getVar(*this, client, "key"));
        setVar(*this, mob, "ckey", getVar(*this, client, "ckey"));
        loginMob(*this, mob);
    }
    return Status::Ok;
}

bool Interp::keyTransfer(const Value& mob, const Value& key) {
    if (!mob.isHeap() || mob.isString() || mob.isList() || !key.isString() || key.str()->len() == 0) return false;
    int t = typeOf(mob);
    if (t < 0 || prog.types[static_cast<size_t>(t)]->atomKind != 4) return false;
    std::string ck = ckeyOf(key.str()->view());
    std::vector<Value> players(clients.begin(), clients.end());
    if (connecting_.isHeap()) players.push_back(connecting_);
    for (const Value& c : players) {
        Value cck = getVar(*this, c, "ckey");
        if (!cck.isString() || cck.str()->view() != ck) continue;
        if (getVar(*this, c, "mob").bits() == mob.bits()) return false;
        setClientMob(c, mob);
        return true;
    }
    return false;
}

// A client ends the same way whether its player leaves or DM deletes it: Del(), with or without the base one, then the
// mob's Logout(), and then it is gone.
void Interp::endClient(Value client) {
    if (!client.isHeap() || client.datum()->deleted()) return;
    if (std::find_if(endingClients_.begin(), endingClients_.end(),
                     [&](const Value& v) { return v.identical(client); }) != endingClients_.end())
        return;  // del(src) in its own Del()
    endingClients_.push_back(client);
    if (host) host->clientEnded(client);  // its player is told nothing more
    try {
        callIfAny(*this, client, "Del", Value());
    } catch (const RebootUnwind&) {}
    disconnectClient(client);
    endingClients_.erase(std::find_if(endingClients_.begin(), endingClients_.end(),
                                      [&](const Value& v) { return v.identical(client); }));
    destroyDatum(client.datum(), 1);
}

// The player of a deleted mob goes with it. The client has no mob then, and no Logout() is run.
void Interp::endPlayerOf(Atom* mob) {
    const Value gone = Value::of(mob);
    for (const Value& c : std::vector<Value>(clients.begin(), clients.end())) {
        if (c.datum()->deleted() || getVar(*this, c, "mob").bits() != gone.bits()) continue;
        setVar(*this, c, "mob", Value());
        endClient(c);
    }
}

void Interp::disconnectClient(const Value& client) {
    Value old = getVar(*this, client, "mob");
    setVar(*this, client, "mob", Value());
    if (old.isHeap()) {
        setVar(*this, old, "client", Value());
        callIfAny(*this, old, "Logout", old);
    }
    clients.erase(std::remove_if(clients.begin(), clients.end(), [&](const Value& v) { return v.identical(client); }),
                  clients.end());
}

// A mob with no client whose ckey is this client's: the body its player left.
static Value leftBody(Interp& in, const Value& c) {
    Value ck = getVar(in, c, "ckey");
    if (!ck.isString() || ck.str()->len() == 0) return Value();
    IdTable& tab = in.heap.table(Tag::Mob);
    for (uint32_t id = 0, end = tab.bound(); id < end; ++id) {
        auto* a = static_cast<Atom*>(tab.get(id));
        if (!a || a->deleted()) continue;
        Value m = Value::of(a);
        Value mk = getVar(in, m, "ckey");
        if (mk.isString() && mk.str()->view() == ck.str()->view() && getVar(in, m, "client").isNull()) return m;
    }
    return Value();
}

// The base client/New(): the body the player left, else a new world.mob, becomes the client's mob and is logged in.
static void giveClientMob(Interp& in, const Value& c) {
    if (!getVar(in, c, "mob").isNull()) return;
    Value made = leftBody(in, c);
    if (!made.isHeap()) {
        const DmString* mobName = in.heap.strings().find("mob");
        Value mt = mobName ? in.worldVar(mobName) : Value();
        int t = mt.tag() == Tag::DatumType ? static_cast<int>(mt.immediateId()) : in.prog.typeByPath("/mob");
        if (t < 0) return;
        made = in.instantiate(t);
        const DmString* mn = in.heap.strings().find("New");
        ProcInfo* mp = mn ? in.prog.findProc(t, mn) : nullptr;
        if (mp) in.callFromNative(mp, made, {}, made);
        // The mob made for a connecting client takes its key as its name and the account's gender, whatever New()
        // chose, before Login().
        setVar(in, made, "name", getVar(in, c, "key"));
        setVar(in, made, "gender", getVar(in, c, "gender"));
    }
    in.setClientMob(c, made);
}

int Interp::clientDirOfProc(std::string_view n) {
    if (n == "North") return 1;
    if (n == "South") return 2;
    if (n == "East") return 4;
    if (n == "West") return 8;
    if (n == "Northeast") return 5;
    if (n == "Northwest") return 9;
    if (n == "Southeast") return 6;
    if (n == "Southwest") return 10;
    return 0;
}

static ProcInfo* moveProcOf(Interp& in, const Value& recv) {
    const DmString* n = in.heap.strings().find("Move");
    int t = in.typeOf(recv);
    return n && t >= 0 ? in.prog.findProc(t, n) : nullptr;
}

Value Interp::clientMoveDefault(const Value& client, const Value& dest, int dir, const Value& usr) {
    return mobMoveDefault(getVar(*this, client, "mob"), dest, dir, usr);
}

Value Interp::mobMoveDefault(const Value& mob, const Value& dest, int dir, const Value& usr) {
    Atom* ma = atomOf(mob);
    if (!ma) return Value::number(0);
    if (ProcInfo* mp = moveProcOf(*this, mob)) return callFromNative(mp, mob, {dest, Value::number(float(dir))}, usr);
    Atom* to = atomOf(dest);
    if (!to) {
        if (dir) face(ma, dir);
        return Value::number(0);
    }
    return moveAtom(ma, to, dir);
}

// The base /client/North() ... /client/Southwest(): client.Move(get_step(mob, dir), dir), the client's own Move()
// when it has one. A world with no /client type has no client (null here): the step is the mob's alone.
Value Interp::clientStepDefault(const Value& client, int dir, const Value& usr) {
    return clientStepDefault(client, client.isHeap() ? getVar(*this, client, "mob") : usr, dir, usr);
}

Value Interp::clientStepDefault(const Value& client, const Value& mob, int dir, const Value& usr) {
    Atom* at = atomOf(mob);
    while (at && at->tag() != Tag::Turf) at = at->loc;
    Value dest;
    if (at) {
        int x, y, z;
        coordsOf(at, x, y, z);
        int dx = (dir & 4) ? 1 : (dir & 8) ? -1 : 0, dy = (dir & 1) ? 1 : (dir & 2) ? -1 : 0;
        if (Atom* t = x >= 1 ? turfAt(x + dx, y + dy, z) : nullptr) dest = Value::of(t);
    }
    if (client.isHeap())
        if (ProcInfo* cp = moveProcOf(*this, client))
            return callFromNative(cp, client, {dest, Value::number(float(dir))}, usr);
    return mobMoveDefault(mob, dest, dir, usr);
}

Value Interp::clientDefaultNew(const Value& c) {
    giveClientMob(*this, c);
    return getVar(*this, c, "mob");
}

Value Interp::connectClient(const std::string& key, const std::string& address, int major, int build, float zone,
                            uint32_t computerId) {
    int ct = prog.typeByPath("/client");
    if (ct < 0) return Value();
    Value c = heap.newDatum(prog.types[static_cast<size_t>(ct)]->ot.get(), Tag::Client);
    c.datum()->vmFlags = static_cast<uint32_t>(ct);
    applyPlan(c, ct);
    for (const char* lv : {"screen", "images", "verbs"})  // the client's own lists exist from the start
        if (!getVar(*this, c, lv).isList()) setVar(*this, c, lv, heap.newList());
    if (Value l = getVar(*this, c, "verbs"); l.isList() && !l.list()->size()) fillVerbs(l.list(), ct);
    for (const char* lv : {"screen", "images"})  // each holds an object once
        if (Value l = getVar(*this, c, lv); l.isList()) l.list()->setRole(List::kUnique);
    setVar(*this, c, "key", str(key));
    setVar(*this, c, "ckey", str(ckeyOf(key)));
    setVar(*this, c, "connection", str("seeker"));
    if (!address.empty()) setVar(*this, c, "address", str(address));
    if (computerId) setVar(*this, c, "computer_id", str(std::to_string(computerId)));
    setVar(*this, c, "byond_version", num(major));
    if (build > 0) setVar(*this, c, "byond_build", num(build));
    setVar(*this, c, "timezone", num(zone));
    // client.view is world.view unless the /client type declares its own: a radius for an odd square, "WxH" else.
    if (const DmString* vn = heap.strings().find("view"); vn && getVar(*this, c, "view").isNull())
        setVar(*this, c, "view", worldVar(vn));
    const DmString* nn = heap.strings().find("New");
    ProcInfo* np = nn ? prog.findProc(ct, nn) : nullptr;
    lastSlept = nullptr;
    connecting_ = c;
    if (np) callFromNative(np, c, {});
    connecting_ = Value();
    if (c.datum()->deleted()) return c;  // turned away in its New()
    clients.push_back(c);
    if (!np) {
        giveClientMob(*this, c);
    } else if (lastSlept && getVar(*this, c, "mob").isNull()) {
        // New() parked: until it calls the base one, or sets a mob, the client has none.
        onFinish(lastSlept, [this, c](Value) { endIfNoMob(c); });
        lastSlept = nullptr;
    } else {
        endIfNoMob(c);
    }
    return c;
}

// A client whose New() left it without a mob is sent away, whatever New() returned.
void Interp::endIfNoMob(const Value& client) {
    if (!client.datum()->deleted() && getVar(*this, client, "mob").isNull()) endClient(client);
}

}  // namespace within::vm
