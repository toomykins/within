// The var-ref resolver: locals, arguments, globals, src/usr/dot, obj.field chains and the cached receiver register.
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <unordered_set>

#include "ops.h"
#include "text.h"

namespace within::vm {

Value makeList(Interp& in) { return in.heap.newList(); }

namespace {

uint32_t localCount(const Frame& f) { return f.proc->nlocals; }
uint32_t argSlots(const Frame& f) { return f.nslots - f.proc->nlocals; }

void setReceiver(Frame& f, const Value& v) { f.cached = v.isNull() ? nullReceiver() : v; }

}  // namespace

Status readPlace(Interp& in, Frame& f, int32_t node, Place& at, Value& out) {
    const Code& c = *f.code;
    const VRNode& n = c.vr[static_cast<size_t>(node)];
    at.node = node;
    if (n.kind == VK::Then) {
        Status s = in.loadRef(f, c, n.sub, at.recv);
        if (s != Status::Ok) return s;
        setReceiver(f, at.recv);
        at.node = static_cast<int32_t>(n.idx);
    } else if (n.kind == VK::Field && n.name) {
        Status s = in.loadRef(f, c, n.sub, at.recv);
        if (s != Status::Ok) return s;
        if (at.recv.isNull())
            return in.raise(f, "Cannot read null.%s", n.name ? std::string(n.name->view()).c_str() : "?");
        f.cached = at.recv;
        at.field = &n;
        return in.siteField(f, at.recv, n, out);
    }
    return in.loadRef(f, c, at.node, out);
}

Status writePlace(Interp& in, Frame& f, Place& at, Value v) {
    return at.field ? in.siteStore(f, at.recv, *at.field, std::move(v))
                    : in.storeRef(f, *f.code, at.node, std::move(v));
}

// The built-in vars and those the world type declares; two compiled settings are not among them.
bool Interp::worldHas(const DmString* name) const {
    const std::string_view n = name->view();
    if (name == prog.nm.vars || isWorldVarName(n) || n == "map_cpu" || n == "process" || n == "timezone" ||
        n == "movement_mode")
        return true;
    return !worldDatum_.isHeap() || worldDatum_.datum()->type()->slotOf(name) != ObjType::kNoSlot;
}

// Whether the world stands still while nobody is connected.
bool Interp::sleepsOffline() const {
    const uint16_t s = worldDatum_.isHeap() ? worldDatum_.datum()->type()->slotOf(heap.strings().find("sleep_offline"))
                                            : ObjType::kNoSlot;
    return s == ObjType::kNoSlot ? prog.dmb.sleepOffline : truthy(worldDatum_.datum()->get(s));
}

Value Interp::worldVar(const DmString* name) {
    std::string_view n = name->view();
    const auto& w = prog.dmb.world;
    if (n == "log") return worldLog();
    if ((n == "mob" && worldMobCleared_) || (n == "name" && worldNameCleared_)) return Value();
    if (n == "turf" || n == "mob" || n == "area") {
        if (worldDatum_.isHeap()) {
            uint16_t s = worldDatum_.datum()->type()->slotOf(name);
            if (s != ObjType::kNoSlot && worldDatum_.datum()->vmFlags != 0xffffffffu) {
                const Value& v = worldDatum_.datum()->get(s);
                if (!v.isNull()) return v;
            }
        }
        const std::string& path = n == "turf" ? w.turfPath : n == "mob" ? w.mobPath : w.areaPath;
        int t = path.empty() ? -1 : prog.typeByPath(path);
        return t < 0 ? Value() : typeValue(t);
    }
    if (n == "time") return num(worldTime());
    if (n == "tick_lag") return num(tickLag());
    if (n == "fps") return num(std::round(1000.0 / tickLagMs_));
    if (n == "name") {
        if (worldDatum_.isHeap()) {
            uint16_t s = worldDatum_.datum()->type()->slotOf(name);
            if (s != ObjType::kNoSlot && !worldDatum_.datum()->get(s).isNull()) return worldDatum_.datum()->get(s);
        }
        return w.name.empty() ? Value() : str(w.name);
    }
    if (n == "maxx") return num(worldInitDone_ ? maxX_ : prog.dmb.grid.maxX);
    if (n == "maxy") return num(worldInitDone_ ? maxY_ : prog.dmb.grid.maxY);
    if (n == "maxz") return num(worldInitDone_ ? maxZ_ : prog.dmb.grid.maxZ);
    if (n == "byond_version") return num(516);
    if (n == "byond_build") return num(1684);
    if (n == "system_type") return str("UNIX");
    if (n == "tick_usage") return num(tickUsage());
    if (n == "cpu") return num(cpuAverage());
    if (n == "movement_mode") return num(float(moveMode()));
    if (n == "map_cpu" || n == "map_format" || n == "reachable") return num(0);
    if (n == "port") return num(worldPort);
    if (n == "process") return num(::getpid());
    if (n == "host") return str("");
    if (n == "timezone") {
        const std::time_t now = std::time(nullptr);
        std::tm local{};
        ::localtime_r(&now, &local);
        return num(double(local.tm_gmtoff) / 3600.0);
    }
    if (n == "sleep_offline") return num(sleepsOffline() ? 0 : 1);
    if (n == "loop_checks") return num(prog.dmb.loopChecksOff ? 0 : 1);
    if (n == "realtime") return num(double(float(wallDs())));
    if (n == "timeofday") return num(timeOfDay());
    if (n == "contents") {
        Value l = heap.newList();
        for (Tag t : {Tag::Mob, Tag::Obj, Tag::Area}) {
            IdTable& tab = heap.table(t);
            for (uint32_t id = 0, end = tab.bound(); id < end; ++id) {
                auto* a = static_cast<Atom*>(tab.get(id));
                if (a && !a->deleted()) l.list()->append(Value::of(a));
            }
        }
        for (Atom* t : grid_)
            if (t) l.list()->append(Value::of(t));
        l.list()->setRole(List::kContents);
        return l;
    }
    if (n == "params") {  // an empty list, not null, when the server was started without parameters
        if (!worldParams_.isList()) worldParams_ = paramsToList(*this, std::exchange(startParams, {}));
        return worldParams_;
    }
    if (worldDatum_.isHeap()) {
        uint16_t s = worldDatum_.datum()->type()->slotOf(name);
        if (s != ObjType::kNoSlot && !worldDatum_.datum()->get(s).isNull()) return worldDatum_.datum()->get(s);
    }
    // What the world record says when no /world var holds a value.
    if (n == "view") {
        // A world that declares no view shows a compiled map of up to 21 by 21 tiles whole.
        const int mx = prog.dmb.grid.maxX, my = prog.dmb.grid.maxY;
        if (prog.dmb.worldViewUnset && mx > 0 && my > 0 && mx <= 21 && my <= 21)
            return mx == my && mx % 2 == 1 ? num((mx - 1) / 2) : str(std::to_string(mx) + "x" + std::to_string(my));
        if (w.viewW > 0 && w.viewH > 0) {
            if (w.viewW == w.viewH && w.viewW % 2 == 1) return num((w.viewW - 1) / 2);
            return str(std::to_string(w.viewW) + "x" + std::to_string(w.viewH));
        }
        return num(w.worldView >= 0 ? w.worldView : 5);
    }
    if (n == "icon_size") return num(prog.dmb.iconSize());
    if (n == "hub") return w.hub.empty() ? Value() : str(w.hub);
    if (n == "status") return w.status.empty() ? Value() : str(w.status);
    if (n == "version") return num(w.version);
    if (n == "game_state") return num(0);
    if (n == "visibility") return num(1);
    return Value();
}

namespace {

// DM numbers truncate toward zero when they land in an integer field.
int toInt(const Value& v) { return v.isNumber() ? int(v.num()) : 0; }

}  // namespace

// One of an atom's own lists (overlays, filters, vis_contents, ...), made on first use with the role it plays.
Value Interp::lazyList(Datum* d, uint16_t slot, const DmString* name) {
    Value cur = d->get(slot);
    if (cur.isList()) return cur;
    const auto& nm = prog.nm;
    cur = heap.newList();
    d->set(slot, cur);
    if (name == nm.verbs) fillVerbs(cur.list(), static_cast<int>(d->vmFlags));
    if (name == nm.overlays || name == nm.underlays) {
        cur.list()->setView(List::kOverlays, Value());
        if (prog.types[d->vmFlags]->path.rfind("/mutable_appearance", 0) == 0) cur.list()->setLiveEntries();
    }
    if (name == nm.vis_contents) addVisHolder(d, cur.list()), cur.list()->setRole(List::kUnique);
    if (name == nm.filters && prog.types[d->vmFlags]->visFamily != kVisMutable) {  // there it is a list like any other
        cur.list()->setRole(List::kFilters);
        noteFilterList(d, cur.list());
    }
    return cur;
}

// An atom's transform reads as a fresh /matrix every time: identity when never assigned, else a copy, so
// `M = A.transform; M.a = 5` and `A.transform.Scale(3)` leave A as it was.
Value Interp::transformCopy(const Value& stored) {
    int t = prog.typeByPath("/matrix");
    if (t < 0) return stored;
    Value m = instantiate(t);
    Datum* md = m.datum();
    static const char* const kn[6] = {"a", "b", "c", "d", "e", "f"};
    Datum* sd =
        stored.isHeap() && !stored.isString() && !stored.isList() && typeOf(stored) == t ? stored.datum() : nullptr;
    for (int k = 0; k < 6; ++k) {
        const DmString* n = heap.strings().find(kn[k]);
        uint16_t sl = n ? md->type()->slotOf(n) : ObjType::kNoSlot;
        if (sl == ObjType::kNoSlot) continue;
        Value v = sd ? sd->get(sd->type()->slotOf(n)) : Value::number(k == 0 || k == 4 ? 1.0f : 0.0f);
        md->set(sl, v.isNumber() ? v : Value::number(0));
    }
    return m;
}

Status Interp::getField(Frame& f, const Value& recv, const DmString* name, Value& out) {
    if (!name) return defect(f, "a var-ref names a string the code table does not hold");
    // Text, a number and a file have no vars.
    if (recv.isString() || recv.isNumber() || isFileValue(recv) ||
        (recv.tag() == Tag::World && recv.immediateId() == 1) ||
        (static_cast<uint8_t>(recv.tag()) == Program::kResourceTag && prog.resourceOf(recv)))
        return raise(f, "Cannot read %s.%s", dmOperand(recv).c_str(), std::string(name->view()).c_str());
    if (recv.tag() == Tag::World) {
        const auto& nm = prog.nm;
        if (name == nm.world_time || name == nm.tick_usage || name == nm.tick_lag || name == nm.timeofday) {
            out = name == nm.timeofday ? num(timeOfDay())
                                       : num(name == nm.world_time   ? worldTime()
                                             : name == nm.tick_usage ? tickUsage()
                                                                     : tickLag());
            return Status::Ok;
        }
        if (name->view() == "cache_lifespan" || name->view() == "executor")
            return raise(f, "Cannot read from world.%s.", std::string(name->view()).c_str());
        if (!worldHas(name)) return raise(f, "undefined variable world/var/%s", std::string(name->view()).c_str());
        out = name == prog.nm.vars ? varsOf(recv) : worldVar(name);
        return Status::Ok;
    }
    if (!recv.isHeap()) {
        if (recv.tag() == Tag::Gone) return raise(f, "Cannot read .%s", std::string(name->view()).c_str());
        if (isCallee(recv)) return calleeField(f, recv, name, out);
        if (recv.tag() == Program::kGlobalVarsTag) return globalNamed(f, name, out);
    }
    if (static_cast<uint8_t>(recv.tag()) == 0x26) {  // a proc path tells its path as its type
        const ProcInfo* p = prog.procAt(recv.immediateId());
        const std::string_view n = name->view();
        out = Value();
        if (name == prog.nm.type)
            out = str(toText(recv));
        else if (p && n == "name" && p->name)
            out = Value::of(const_cast<DmString*>(p->name));
        else if (p && (n == "desc" || n == "category")) {
            const std::string text = n == "desc" ? prog.descOf(*p) : prog.categoryOf(*p);
            if (!text.empty()) out = str(text);
        }
        return Status::Ok;
    }
    if (recv.tag() == Tag::DatumType && name == prog.nm.parent_type) {  // /a/b.parent_type is /a
        int t = static_cast<int>(recv.immediateId());
        int p = t >= 0 && t < prog.typeCount() ? prog.types[static_cast<size_t>(t)]->parent : -1;
        out = p < 0 ? Value() : typeValue(p);
        return Status::Ok;
    }
    if (recv.tag() == Tag::DatumType) {  // its compiled defaults; a name nobody gave is the path's leaf
        Status st = initialOf(f, recv, name, out);
        const TypeInfo* t = recv.immediateId() < prog.types.size() ? prog.types[recv.immediateId()].get() : nullptr;
        if (t && out.isNull() && name->view() == "name" && (t->atomRooted || t->ot->slotOf(name) == ObjType::kNoSlot)) {
            std::string p = typePath(recv);
            out = str(p.substr(p.rfind('/') + 1));
        }
        return st;
    }
    if (recv.isList()) {
        if (name->view() == "len") {
            out = num(recv.list()->size());
        } else if (name == prog.nm.type) {
            if (recv.list()->role() == List::kFilters && !recv.list()->liveEntries()) {
                const Datum* w = filterWearer(recv.list());
                return raise(f, "Cannot read %s.type",
                             w && w->tag() != Tag::Image ? dmOperand(Value::of(const_cast<Datum*>(w))).c_str() : "");
            }
            out = recv.list()->role() == List::kAlist && prog.alistType >= 0
                      ? typeValue(prog.alistType)
                      : Value::immediate(Tag(0x28), 0);  // the /list type constant
        } else if (name == prog.nm.tag || name == prog.nm.vars || name == prog.nm.parent_type) {
            out = Value();
        } else {
            return raise(f, "undefined variable list/var/%s", std::string(name->view()).c_str());
        }
        return Status::Ok;
    }
    if (recv.isHeap() && !recv.isString()) {
        Datum* d = recv.datum();
        const auto& nm = prog.nm;
        if (prog.isOwnType(d->vmFlags)) {
            if (d->vmFlags == static_cast<uint32_t>(prog.filterType)) return filterGetVar(f, d, name->view(), out);
            if (d->vmFlags == static_cast<uint32_t>(prog.saveType) && saveGetVar(*this, recv, name->view(), out))
                return Status::Ok;
            if (pointed(recv)) return pointedField(f, recv, name, out);
        }
        uint16_t slot = d->type()->slotOf(name);
        if (slot != ObjType::kNoSlot) {
            if (Value* cell = staticCell(d, name)) {
                out = *cell;
                return Status::Ok;
            }
            if (recv.tag() == Tag::Client && clientDerivedVar(recv, name->view(), out)) return Status::Ok;
            if (d->frozen()) [[unlikely]]
                return lookField(f, recv, name, slot, out);
            const Value& v = d->get(slot);
            if (v.isNull() && (prog.types[d->vmFlags]->atomRooted || prog.types[d->vmFlags]->dirRule == 2) &&
                isLazyListName(name)) {
                out = lazyList(d, slot, name);
                if (name == nm.vis_locs) refreshVisLocs(d, out);
                return Status::Ok;
            }
            if (name == nm.appearance && (prog.types[d->vmFlags]->atomRooted || prog.types[d->vmFlags]->dirRule == 2)) {
                out = lookOf(recv);
                return Status::Ok;
            }
            if (name == nm.group && d->tag() == Tag::Mob) {
                if (v.isNull()) {
                    out = heap.newList();
                    out.list()->setRole(List::kGroup);
                    d->set(slot, out);
                    return Status::Ok;
                }
                if (v.isList())  // a deleted mob has left
                    while (v.list()->removeLast(Value())) {}
            }
            if (name == nm.vis_locs && v.isList()) refreshVisLocs(d, v);
            if (name->view() == "transform" &&
                (prog.types[d->vmFlags]->atomRooted || prog.types[d->vmFlags]->dirRule == 2)) {
                out = transformCopy(v);
                return Status::Ok;
            }
            if (name == nm.color && v.isList() && prog.types[d->vmFlags]->visFamily &&
                prog.types[d->vmFlags]->visFamily != kVisMutable) {  // a copy each time, as a transform is
                out = heap.newList(v.list()->size());
                for (const Value& e : *v.list()) out.list()->append(e);
                return Status::Ok;
            }
            out = v;
            return Status::Ok;
        }
        if (name == nm.type) {
            out = typeValue(static_cast<int>(d->vmFlags));
            return Status::Ok;
        }
        if (name == nm.vars) {
            if (d->frozen()) return undefinedVar(f, recv, name);
            if (isPixloc(*this, recv) || isVector(*this, recv)) return raise(f, "undefined variable pixloc/var/vars");
            out = varsOf(recv);
            return Status::Ok;
        }
        if (name == nm.parent_type) {
            int p = prog.types[d->vmFlags]->parent;
            out = p < 0 ? Value() : typeValue(p);
            return Status::Ok;
        }
        const TypeInfo& ti = *prog.types[d->vmFlags];
        if (ti.atomRooted && ti.atomKind) {
            auto* a = static_cast<Atom*>(d);
            if (name == nm.loc) {
                out = a->loc ? Value::of(a->loc) : Value();
                return Status::Ok;
            }
            if (name == nm.x || name == nm.y || name == nm.z) {
                int x, y, z;
                coordsOf(a, x, y, z);
                out = num(name == nm.x ? x : name == nm.y ? y : z);
                return Status::Ok;
            }
            if (name == nm.contents) {
                out = contentsView(a);
                return Status::Ok;
            }
            if (ti.movable && name->view() == "locs") {
                out = locsOf(a);
                return Status::Ok;
            }
            if (name->view() == "pixloc") {  // the bounds' south-west corner
                out = boundPixloc(*this, a, 10);
                return Status::Ok;
            }
        }
        if (d->vmFlags == static_cast<uint32_t>(prog.vectorType) && vectorGet(*this, recv, name->view(), out))
            return Status::Ok;
        if (isPixloc(*this, recv) && pixlocGet(*this, recv, name->view(), out)) return Status::Ok;
        if (!d->frozen() && derivedVar(recv, name, out)) return Status::Ok;
        if (d->vmFlags == static_cast<uint32_t>(prog.saveType)) {
            out = Value();
            return Status::Ok;
        }
        return undefinedVar(f, recv, name);
    }
    out = Value();
    return Status::Ok;
}

// initial(x.name): the compiled default of the var on x's type, whatever x holds now.
Status Interp::initialOf(Frame& f, const Value& recv, const DmString* name, Value& out) {
    out = Value();
    int t = -1;
    if (recv.tag() == Tag::DatumType)
        t = static_cast<int>(recv.immediateId());
    else if (recv.isHeap() && !recv.isString() && !recv.isList())
        t = static_cast<int>(recv.datum()->vmFlags);
    if (t < 0) return Status::Ok;
    const TypeInfo& ti = *prog.types[static_cast<size_t>(t)];
    if (name == prog.nm.type) {
        out = typeValue(t);
        return Status::Ok;
    }
    if (name == prog.nm.parent_type) {
        out = ti.parent < 0 ? Value() : typeValue(ti.parent);
        return Status::Ok;
    }
    if (name == prog.nm.vars && recv.isHeap()) return getField(f, recv, name, out);
    uint16_t slot = ti.ot->slotOf(name);
    if (slot != ObjType::kNoSlot) out = ti.namedAt(slot);  // a var the type lacks reads null, silently
    for (const auto& st : ti.statics)
        if (st.first == name && size_t(globalSlot(st.second)) < globals.size())
            out = globals[size_t(globalSlot(st.second))];
    if (ti.atomKind || ti.dirRule == 2) {
        const std::string_view n = name->view();
        if (n == "animate_movement" || n == "override") {
            out = Value();
        } else if (n == "transform") {
            out = transformCopy(out);
        } else if (n == "name" && ti.dirRule == 2 && out.isString() && out.str()->view().empty()) {
            out = Value();
        } else if (n == "mouse_drop_pointer" && out.isNull()) {
            out = num(1);
        } else if (n == "appearance") {
            out = lookOf(typeValue(t));
        } else if (n == "pixel_step_size" && slot == ObjType::kNoSlot) {
            return initialOf(f, recv, heap.strings().find("glide_size"), out);
        } else if (n == "bounds" && ti.movable) {
            Value box[4];
            const char* const sides[4] = {"bound_x", "bound_y", "bound_width", "bound_height"};
            for (int k = 0; k < 4; ++k) initialOf(f, recv, heap.strings().find(sides[k]), box[k]);
            out =
                str(boundsText(toI32(numOf(box[0])), toI32(numOf(box[1])), toI32(numOf(box[2])), toI32(numOf(box[3]))));
        } else if (n == "visibility") {
            uint16_t s = ti.ot->slotOf(heap.strings().find("invisibility"));
            out = num(s == ObjType::kNoSlot || numOf(ti.namedAt(s)) == 0);
        } else if (n == "x" || n == "y" || n == "z") {
            out = num(0);
            if (ti.atomKind == 1 && recv.isHeap()) return getField(f, recv, name, out);
        } else if (n == "loc" && ti.atomKind == 1 && recv.isHeap()) {
            return getField(f, recv, name, out);
        }
    }
    if (name == prog.nm.color && ti.colorMatrix) {
        out = heap.newList(uint32_t(ti.colorMatrix->size()));
        for (float x : *ti.colorMatrix) out.list()->append(Value::number(x));
    }
    return Status::Ok;
}

// The shared cell of a var/global or var/static the datum's type declares, null for an ordinary var.
Value* Interp::staticCell(Datum* d, const DmString* name) {
    const auto& st = prog.types[d->vmFlags]->statics;
    if (st.empty()) return nullptr;
    for (const auto& e : st)
        if (e.first == name) {
            size_t g = size_t(globalSlot(e.second));
            if (g >= globals.size()) globals.resize(g + 1);
            return &globals[g];
        }
    return nullptr;
}

// `datum.vars[name] = v` writes the var.
Status Interp::setVarsEntry(Frame& f, List* l, const Value& key, Value v) {
    Value owner = l->viewOwner();
    if (!key.isString())
        return raise(f, "%s", key.isNumber() ? "cannot write to indexed value in this type of list" : "bad index");
    const DmString* name = key.str();
    if (owner.tag() == Program::kGlobalVarsTag) {
        auto it = prog.globalNamed.find(name);
        if (it == prog.globalNamed.end())
            return raise(f, "Global var %s does not exist.", std::string(name->view()).c_str());
        if (it->second.isConst) return raise(f, "Cannot modify %s.", std::string(name->view()).c_str());
        if (it->second.entry < globals.size()) globals[it->second.entry] = std::move(v);
        return Status::Ok;
    }
    bool known = owner.tag() == Tag::World;
    if (owner.isHeap() && !owner.isString() && !owner.isList()) {
        Datum* d = owner.datum();
        const TypeInfo& ti = *prog.types[d->vmFlags];
        for (const DmString* c : ti.consts)
            if (c == name)
                return raise(f, "Cannot write to %s/var/const/%s\n", ti.path.c_str(),
                             std::string(name->view()).c_str());
        if (Status st; setDerivedVar(f, owner, name, v, st)) return st;
        known = d->type()->slotOf(name) != ObjType::kNoSlot ||
                (ti.atomRooted && ti.atomKind &&
                 (name == prog.nm.loc || name == prog.nm.x || name == prog.nm.y || name == prog.nm.z ||
                  name == prog.nm.contents || name->view() == "pixloc"));
    }
    if (!known)
        return raise(f, "Undefined variable %s/var/%s\n", typePath(owner).c_str(), std::string(name->view()).c_str());
    return setField(f, owner, name, std::move(v));
}

Status Interp::lookField(Frame& f, const Value& look, const DmString* name, uint16_t slot, Value& out) {
    if (isLazyListName(name) && name != prog.nm.vis_contents && name != prog.nm.vis_locs) {
        const Value& held = look.datum()->peek(slot);
        out = heap.newList();
        if (held.isList())
            for (const Value& e : *held.list()) out.list()->append(e);
        if (name == prog.nm.overlays || name == prog.nm.underlays) out.list()->setView(List::kOverlays, Value());
        if (name == prog.nm.filters) out.list()->setRole(List::kFilters);
        return Status::Ok;
    }
    const std::string_view n = name->view();
    if (n == "loc" || n == "x" || n == "y" || n == "z" || n == "vars" || n == "vis_contents" || n == "vis_locs")
        return raise(f, "undefined variable /var/%s", std::string(n).c_str());
    if (name == prog.nm.appearance) {
        out = look;
        return Status::Ok;
    }
    const Value v = look.datum()->peek(slot);
    out = name == prog.nm.transform ? (v.isNull() ? identityMatrix(*this) : transformCopy(v)) : v;
    return Status::Ok;
}

void Interp::storeWorldVar(const DmString* name, Value v) {
    if (!worldDatum_.isHeap()) return;
    Datum* d = worldDatum_.datum();
    uint16_t slot = d->type()->slotOf(name);
    if (slot == ObjType::kNoSlot) {
        ObjType* root = d->type();
        while (root->parent()) root = const_cast<ObjType*>(root->parent());
        slot = root->declare(Value::of(const_cast<DmString*>(name)), Value());
    }
    d->set(slot, std::move(v));
}

Status Interp::setField(Frame& f, const Value& recv, const DmString* name, Value v) {
    if (!name) return defect(f, "a var-ref names a string the code table does not hold");
    if (recv.isNull()) return raise(f, "Cannot modify null.%s.", name ? std::string(name->view()).c_str() : "?");
    if (recv.tag() == Tag::DatumType)
        return raise(f, "Cannot modify %s.%s.", typePath(recv).c_str(), std::string(name->view()).c_str());
    const bool resource = static_cast<uint8_t>(recv.tag()) == Program::kResourceTag && prog.resourceOf(recv);
    if (recv.isNumber() || recv.isString() || resource || isFileValue(recv) ||
        static_cast<uint8_t>(recv.tag()) == 0x26 || isCallee(recv) || recv.tag() == Tag::Gone ||
        (recv.tag() == Tag::World && recv.immediateId() == 1)) {
        const std::string what =
            recv.isNumber() || recv.tag() == Tag::World || recv.tag() == Tag::Gone ? "null" : toText(recv);
        return raise(f, "Cannot modify %s.%s.", what.c_str(), std::string(name->view()).c_str());
    }
    if (recv.isList()) {
        if (name->view() != "len" && name != prog.nm.tag && name != prog.nm.type && name != prog.nm.vars &&
            name != prog.nm.parent_type)
            return raise(f, "undefined variable list/var/%s", std::string(name->view()).c_str());
        if (name->view() == "len") {
            if (recv.list()->fixedView()) return raise(f, "special list may not be cut");
            double n = v.isNumber() ? v.num() : 0;
            if (recv.list()->contentsView()) return contentsResize(*this, f, recv.list(), n);
            if (n >= kMaxListLen) {
                outOfMemory();
                recv.list()->resize(0);
                return Status::Ok;
            }
            recv.list()->resize(n < 0 ? 0 : static_cast<uint32_t>(n));
        }
        return Status::Ok;
    }
    if (recv.tag() == Tag::World) {
        std::string_view n = name->view();
        static constexpr std::string_view kReadOnly[] = {
            "area",      "byond_build",      "byond_version", "contents",   "cpu",           "host",
            "icon_size", "internet_address", "loop_checks",   "map_format", "movement_mode", "port",
            "reachable", "realtime",         "system_type",   "timeofday",  "timezone",      "turf"};
        static constexpr std::string_view kNoWrite[] = {"map_cpu", "process", "tick_usage", "url", "view"};
        if (std::find(std::begin(kReadOnly), std::end(kReadOnly), n) != std::end(kReadOnly))
            return raise(f, "Cannot write to world.%s.", std::string(n).c_str());
        if (!worldHas(name) || std::find(std::begin(kNoWrite), std::end(kNoWrite), n) != std::end(kNoWrite))
            return raise(f, "undefined variable world/var/%s", std::string(n).c_str());
        if (n == "log" && (isFileValue(v) || v.isNull())) {  // null resets the log, and is a path check too
            if (Status st = checkDisk(f, v.isNull() ? std::string() : filePath(v)); st != Status::Ok) return st;
        }
        if (n == "log") setLogFile(isFileValue(v) ? filePath(v) : std::string());
        if (n == "params") {
            worldParams_ = v.isList() ? std::move(v) : Value();
            startParams.clear();
            return Status::Ok;
        }
        if (n == "tick_lag" || n == "fps") {
            double x = numOf(v);
            if (x > 0) setTickLagMs(int(std::lround(n == "tick_lag" ? x * 100.0 : 1000.0 / x)));
            return Status::Ok;
        }
        if (n == "maxx" || n == "maxy" || n == "maxz") {
            int nx = maxX_, ny = maxY_, nz = maxZ_;
            int val = toInt(v);
            (n == "maxx" ? nx : n == "maxy" ? ny : nz) = val;
            if (!worldInitDone_) return Status::Ok;
            resizeGrid(nx, ny, nz);
            return Status::Ok;
        }
        if (n == "visibility" || n == "game_state") v = Value::number(truthy(v) ? 1.0f : 0.0f);
        if ((n == "hub" || n == "status" || n == "name") && !v.isString()) v = Value();
        if (n == "name") worldNameCleared_ = v.isNull();
        if (n == "mob") worldMobCleared_ = v.isNull();
        storeWorldVar(name, std::move(v));
        return Status::Ok;
    }
    if (recv.tag() == Tag::Client && name->view() == "mob") return setClientMob(recv, std::move(v));
    if (recv.tag() == Tag::Client) {
        std::string_view n = name->view();
        if (n == "bound_x" || n == "bound_y" || n == "bound_width" || n == "bound_height" || n == "bounds" ||
            n == "virtual_eye")
            return Status::Ok;
    }
    if ((name == prog.nm.key || name == prog.nm.ckey) && keyTransfer(recv, v)) return Status::Ok;
    if (recv.tag() == Tag::Client && (name == prog.nm.screen || name == prog.nm.images || name == prog.nm.verbs)) {
        // client.screen/images/verbs are the client's own lists: what a list or an atom holds replaces the contents,
        // anything else (`client.images = null`) empties it. The list itself is never replaced. A thing is taken once,
        // at its first place, and the first that is none for this list ends it.
        Datum* d = recv.datum();
        uint16_t slot = d->type()->slotOf(name);
        if (slot != ObjType::kNoSlot) {
            Value cur = d->get(slot);
            if (!cur.isList()) {
                cur = heap.newList();
                d->set(slot, cur);
            }
            if (v.isList() && v.list() == cur.list()) return Status::Ok;
            std::vector<Value> items;
            if (Atom* a = atomOf(v); a && name != prog.nm.verbs) v = contentsView(a);
            if (v.isList()) items.assign(v.list()->begin(), v.list()->end());
            cur.list()->resize(0);
            if (cur.list()->role() == List::kVerbs && v.isList()) return verbsAdd(*this, f, cur.list(), v);
            std::unordered_set<uint64_t> there;
            for (Value& e : items) {
                const bool fits = name == prog.nm.images ? e.tag() == Tag::Image && !e.datum()->frozen()
                                                         : e.tag() == Tag::Obj || e.tag() == Tag::Mob;
                if (!fits) return raise(f, "wrong type of value for list");
                if (there.insert(e.bits()).second) cur.list()->append(std::move(e));
            }
            return Status::Ok;
        }
    }
    if (recv.isHeap() && !recv.isString()) {
        Datum* d = recv.datum();
        const auto& nm = prog.nm;
        if (d->frozen() && v.isList() && (v.list()->role() == List::kOverlays || v.list()->role() == List::kFilters))
            return Status::Ok;  // L += x on its copy
        if (d->frozen())
            return raise(f, "Static appearances are not modifiable. (Attempted to assign appearance.%s.)",
                         std::string(name->view()).c_str());
        if (Status st;
            d->vmFlags == static_cast<uint32_t>(prog.vectorType) && vectorSet(*this, f, recv, name->view(), v, st))
            return st;
        if (Status st;
            d->vmFlags == static_cast<uint32_t>(prog.pixlocType) && pixlocSet(*this, f, recv, name->view(), v, st))
            return st;
        if (Value at; prog.isOwnType(d->vmFlags) && pointed(recv)) {
            if (Status s = derefFully(f, recv, at); s != Status::Ok) return s;
            return setField(f, at, name, std::move(v));
        }
        if (d->vmFlags == static_cast<uint32_t>(prog.filterType)) return filterSetVar(f, d, name->view(), v);
        if (d->vmFlags == static_cast<uint32_t>(prog.saveType) && saveSetVar(*this, recv, name->view(), v))
            return Status::Ok;
        if (name == nm.appearance && (prog.types[d->vmFlags]->atomRooted || prog.types[d->vmFlags]->dirRule == 2)) {
            setAppearance(recv, v);
            return Status::Ok;
        }
        uint16_t slot = d->type()->slotOf(name);
        if (slot != ObjType::kNoSlot) {
            if (Value* cell = staticCell(d, name)) {
                *cell = std::move(v);
                return Status::Ok;
            }
            if (name == nm.filters && prog.types[d->vmFlags]->visFamily == kVisMutable) {  // keeps the list it is given
                if (!v.isList()) {
                    if (!v.isNull() && !isFilter(v)) return Status::Ok;
                    Value l = heap.newList();
                    if (isFilter(v)) l.list()->append(std::move(v));
                    v = std::move(l);
                }
                d->set(slot, std::move(v));
                return Status::Ok;
            }
            if (isLazyListName(name) && name != nm.verbs &&
                (prog.types[d->vmFlags]->atomRooted || prog.types[d->vmFlags]->dirRule == 2)) {
                // overlays = X: a list's elements replace the contents of the one list, anything else empties it
                if (name == nm.overlays || name == nm.underlays) {
                    if (Status s = checkFiles(f, v); s != Status::Ok) return s;
                    // Nothing holds this atom's list yet when the slot is bare or shared, so the slot can simply
                    // name the new contents: `overlays = other.overlays` then costs no list of its own.
                    const Value& held = d->peek(slot);
                    bool open = held.isList() && held.list()->id() != 0;  // a list DM may hold a reference to
                    if (!open) {
                        if (!v.isList()) {
                            d->set(slot, Value());
                            return Status::Ok;
                        }
                        const List* src = v.list();
                        if (src->role() == List::kOverlays || src->id() == 0) {
                            if (src->size() == 0) {
                                d->set(slot, Value());
                                return Status::Ok;
                            }
                            if (uint32_t sid = heap.shareList(*src)) {
                                d->setSharedList(slot, sid);
                                return Status::Ok;
                            }
                        }
                    }
                }
                Value cur = lazyList(d, slot, name);
                if (cur.identical(v)) return Status::Ok;  // overlays += x stores the list it changed
                std::vector<Value> items;
                std::string error;
                if (name == nm.filters && v.isList() && v.list()->hasAssoc()) {  // the arguments of one filter()
                    Value one = makeFilter(v.list(), error);
                    if (!error.empty()) return raise(f, "%s", error.c_str());
                    if (!one.isNull()) items.push_back(std::move(one));
                } else if (v.isList())
                    items.assign(v.list()->begin(), v.list()->end());
                else if (v.isHeap() && !v.isString() && typeOf(v) == prog.filterType)
                    items.push_back(v);    // filters = filter(...)
                if (name == nm.filters) {  // some may stand for ones this is about to take out
                    for (Value& e : items)
                        if (isFilter(e)) e = copyFilter(e, nullptr);
                    dropDoubledFilters(items);
                }
                cur.list()->resize(0);
                for (Value& e : items) {
                    if (name == nm.vis_contents && !visTakes(cur.list(), e)) continue;
                    if (cur.list()->role() == List::kOverlays) {
                        if (Value look = overlayEntry(cur.list(), e); !look.isNull())
                            cur.list()->append(std::move(look));
                    } else if (name == nm.filters) {
                        if (isFilter(e)) hangFilter(cur.list(), e);
                    } else {
                        cur.list()->append(std::move(e));
                    }
                }
                return Status::Ok;
            }
            if (name == nm.tag) setTag(d, d->get(slot), v);
            if (name == nm.verbs && (prog.types[d->vmFlags]->atomRooted || prog.types[d->vmFlags]->dirRule == 2))
                return v.isList() && v.identical(d->peek(slot)) ? Status::Ok : raise(f, "Cannot write to atom.verbs.");
            if (name == nm.group && d->tag() == Tag::Mob)
                return v.identical(d->peek(slot)) ? Status::Ok : raise(f, "Cannot write to mob.group.");
            if (isFileValue(v) && name->view() == "icon")
                if (Status s = checkFiles(f, v); s != Status::Ok) return s;
            const bool box = prog.types[d->vmFlags]->movable && isBoxSlot(slot);
            if (box && slot != boxSlots().flags && v.isNumber() && movesByTile(static_cast<Atom*>(d)) &&
                !wholeTiles(slot, v.num()))
                return Status::Ok;
            const char* error = nullptr;
            if (!storeVisual(d, name, v, &error)) return error ? raise(f, "%s", error) : Status::Ok;
            d->set(slot, std::move(v));
            if (box) boxChanged(static_cast<Atom*>(d));
            return Status::Ok;
        }
        const TypeInfo& ti = *prog.types[d->vmFlags];
        if (ti.atomRooted && ti.atomKind) {
            auto* a = static_cast<Atom*>(d);
            if (name == nm.loc) {
                Atom* to = atomOf(v);
                if (PixelSpot spot;
                    ti.atomKind >= 3 && v.isHeap() && !to && isPixloc(*this, v) && pixelTarget(*this, a, v, spot)) {
                    setLoc(a, spot.turf);
                    putSteps(*this, a, spot);
                    return Status::Ok;
                }
                if (!v.isNull() && !to) return raise(f, "bad loc");
                if (ti.atomKind >= 3) setLoc(a, to);
                return Status::Ok;
            }
            if (name == nm.x || name == nm.y || name == nm.z) {
                if (!ti.movable) return raise(f, "Cannot write to atom.%s.", std::string(name->view()).c_str());
                // Assigning a coordinate relocates a movable, with no Entered or Exited.
                int cur[3] = {1, 1, 1};
                if (a->loc && a->loc->tag() == Tag::Turf) coordsOf(a, cur[0], cur[1], cur[2]);
                if (!v.isNumber()) {
                    setLoc(a, nullptr);
                    return Status::Ok;
                }
                cur[name == nm.x ? 0 : name == nm.y ? 1 : 2] = toInt(v);
                setLoc(a, turfAt(cur[0], cur[1], cur[2]));
                return Status::Ok;
            }
            if (name == nm.contents) return contentsAssign(*this, f, a, v);
            if (ti.movable && name->view() == "pixloc") {
                PixelSpot spot;
                if (Atom* t = atomOf(v); t && t->tag() == Tag::Turf)
                    setLoc(a, t);
                else if (isPixloc(*this, v) && pixelTarget(*this, a, v, spot))
                    setLoc(a, spot.turf), putSteps(*this, a, spot);
                else
                    setLoc(a, nullptr);
                return Status::Ok;
            }
        }
        if (Status st; setDerivedVar(f, recv, name, v, st)) return st;
        if (d->vmFlags == static_cast<uint32_t>(prog.saveType)) return Status::Ok;
        if (isVector(*this, recv))
            return raise(f, "undefined variable vector/var/%s", std::string(name->view()).c_str());
        return raise(f, "Undefined variable %s/var/%s\n", recv.tag() == Tag::Image ? "" : typePath(recv).c_str(),
                     std::string(name->view()).c_str());
    }
    return Status::Ok;  // scalar receivers
}

// `&x`: the location x names, resolved now. A pointer is a datum of the engine's own type holding the
// receiver (or none, for a global), the field name, and a kind: 0 field of a datum, 1 global slot.
// A pointer to a local or an argument is not modelled: it would have to outlive its frame.
namespace {

// What a pointer datum stands for (its `k`). Its other vars: o = the object or list, n = the var's name or the list
// key, s = the global, or the frame's serial, with the arg's or local's place in n.
// Kind 2 is a savefile's entry (builtins.cpp).
enum PtrKind { kPtrField = 0, kPtrGlobal = 1, kPtrElem = 3, kPtrLocal, kPtrArg, kPtrSrc, kPtrUsr, kPtrDot };

struct Pointer {
    Value o, n;
    int kind = 0;
    uint32_t s = 0;
};

bool pointerParts(Interp& in, const Value& p, Pointer& out) {
    if (!p.isHeap() || p.isString() || p.isList() || in.typeOf(p) != in.prog.ptrType) return false;
    Datum* d = p.datum();
    auto get = [&](const char* nm) { return d->get(d->type()->slotOf(in.heap.strings().find(nm))); };
    out.o = get("o");
    out.n = get("n");
    out.kind = static_cast<int>(numOf(get("k")));
    out.s = static_cast<uint32_t>(numOf(get("s")));
    return true;
}

// The slot a pointer to something of a running proc leads to; null when the proc has ended.
Value* pointedSlot(Interp& in, const Pointer& p) {
    Frame* fr = in.frameBySerial(p.s);
    if (!fr) return nullptr;
    const uint32_t at = static_cast<uint32_t>(numOf(p.n));
    switch (p.kind) {
        case kPtrLocal: return at < localCount(*fr) ? &fr->slots()[at] : nullptr;
        case kPtrArg: return at < argSlots(*fr) ? &fr->slots()[localCount(*fr) + at] : nullptr;
        case kPtrSrc: return &fr->src;
        case kPtrUsr: return &fr->usr;
        case kPtrDot: return &fr->dot;
        default: return nullptr;
    }
}

}  // namespace

Status Interp::addrOf(Frame& f, const Code& c, const VRNode& n, Value& out) {
    const VRNode& t = c.vr[static_cast<size_t>(n.sub)];
    Value recv, name, slot;
    int kind = kPtrField;
    auto ofFrame = [&](PtrKind k, uint32_t at) {
        kind = k;
        name = num(at);
        slot = num(frameSerial(&f));
    };
    switch (t.kind) {
        case VK::BareField:
            recv = receiverOf(f);
            name = Value::of(const_cast<DmString*>(t.name));
            break;
        case VK::Field: {
            Status s = loadRef(f, c, t.sub, recv);
            if (s != Status::Ok) return s;
            setReceiver(f, recv);
            name = Value::of(const_cast<DmString*>(t.name));
            break;
        }
        case VK::Global:
            kind = kPtrGlobal;
            slot = num(globalSlot(t.idx));
            break;
        case VK::ElemLvalue:
            kind = kPtrElem;
            recv = receiverOf(f);
            name = f.elemIdx;
            break;
        case VK::Local: ofFrame(kPtrLocal, t.idx); break;
        case VK::Arg: ofFrame(kPtrArg, t.idx); break;
        case VK::Src: ofFrame(kPtrSrc, 0); break;
        case VK::Usr: ofFrame(kPtrUsr, 0); break;
        case VK::Dot: ofFrame(kPtrDot, 0); break;
        default: return defect(f, "address-of a ref of kind %d is not modelled", int(t.kind));
    }
    Value p = instantiate(prog.ptrType);
    Datum* d = p.datum();
    auto set = [&](const char* nm, Value v) { d->set(d->type()->slotOf(heap.strings().find(nm)), std::move(v)); };
    set("o", std::move(recv));
    set("n", std::move(name));
    set("k", num(kind));
    set("s", std::move(slot));
    out = std::move(p);
    return Status::Ok;
}

bool Interp::isPointer(const Value& v) const {
    Datum* d = v.datum();
    return numOf(d->get(d->type()->slotOf(heap.strings().find("k")))) != 2;
}

Status Interp::derefLoad(Frame& f, const Value& ptr, Value& out) {
    Pointer p;
    if (!pointerParts(*this, ptr, p)) return raise(f, "bad pointer");
    if (p.kind == kPtrGlobal) {
        out = p.s < globals.size() ? globals[p.s] : Value();
        return Status::Ok;
    }
    if (p.kind == kPtrElem) return elemLoad(f, p.o, p.n, out);
    if (p.kind != kPtrField) {
        const Value* slot = pointedSlot(*this, p);
        out = slot ? *slot : Value();
        return Status::Ok;
    }
    if (p.o.isNull()) return raise(f, "Cannot read null.%s", toText(p.n).c_str());
    return getField(f, p.o, p.n.str(), out);
}

// What a chain of pointers leads to. One that leads back to itself leads nowhere.
Status Interp::derefFully(Frame& f, const Value& ptr, Value& out) {
    Value at = ptr;
    for (int hops = 0; pointed(at); ++hops) {
        if (hops == 256) return raise(f, "bad pointer");
        Value next;
        if (Status s = derefLoad(f, at, next); s != Status::Ok) return s;
        at = std::move(next);
    }
    out = std::move(at);
    return Status::Ok;
}

Status Interp::derefStore(Frame& f, const Value& ptr, Value v) {
    Pointer p;
    if (!pointerParts(*this, ptr, p)) return raise(f, "bad pointer");
    if (p.kind == kPtrGlobal) {
        if (p.s >= globals.size()) globals.resize(p.s + 1);
        globals[p.s] = std::move(v);
        return Status::Ok;
    }
    if (p.kind == kPtrElem) return elemStore(f, p.o, p.n, std::move(v));
    if (p.kind != kPtrField) {
        if (Value* slot = pointedSlot(*this, p)) *slot = std::move(v);
        if (Frame* fr = p.kind == kPtrArg ? frameBySerial(p.s) : nullptr) argStored(*fr, uint32_t(numOf(p.n)));
        return Status::Ok;
    }
    return setField(f, p.o, p.n.str(), std::move(v));
}

// A pointer reads what it points to.
Status Interp::pointedField(Frame& f, const Value& ptr, const DmString* name, Value& out) {
    Value at;
    if (Status s = derefFully(f, ptr, at); s != Status::Ok) return s;
    if (at.isNull()) return raise(f, "Cannot read null.%s", std::string(name->view()).c_str());
    return getField(f, at, name, out);
}

// global.vars[name]
Status Interp::globalNamed(Frame& f, const DmString* name, Value& out) {
    auto it = prog.globalNamed.find(name);
    if (it == prog.globalNamed.end())
        return raise(f, "Global var %s does not exist.", std::string(name->view()).c_str());
    out = it->second.entry < globals.size() ? globals[it->second.entry] : Value();
    return Status::Ok;
}

std::string Interp::pointerText(const Value& ptr) {
    Pointer p;
    if (!pointerParts(*this, ptr, p) || p.kind == 2) return "";
    if (p.kind == kPtrField) return "&" + dmOperand(p.o) + "." + toText(p.n);
    if (p.kind == kPtrElem) return "&" + dmOperand(p.o) + "[" + dmOperand(p.n) + "]";
    if (p.kind == kPtrGlobal) return "&" + prog.dmb.varInitName(0);  // "&NORTH", whichever global it is
    const Frame* fr = frameBySerial(p.s);
    if (!fr) return "";
    const uint32_t at = static_cast<uint32_t>(numOf(p.n));
    std::string name = p.kind == kPtrSrc ? "src" : p.kind == kPtrUsr ? "usr" : p.kind == kPtrDot ? "." : "";
    if (const dmb::Proc* d = fr->proc->d; d && (p.kind == kPtrLocal || p.kind == kPtrArg)) {
        const std::vector<uint32_t>& of = p.kind == kPtrLocal ? d->locals : d->args;
        if (at < of.size()) name = prog.dmb.varInitName(of[at]);
    }
    // The proc that asks names its own variable bare.
    return curTask && curTask->top == fr ? "&" + name : "&<proc[" + std::to_string(p.s) + "]>." + name;
}

Status Interp::elemLoad(Frame& f, const Value& recv, const Value& key, Value& out) {
    if (!recv.isList()) {  // D[k] op= v on a datum: one operator[] read, then one operator[]= write
        if (Value at; pointed(recv)) {
            if (Status s = derefFully(f, recv, at); s != Status::Ok) return s;
            return elemLoad(f, at, key, out);
        }
        if (ProcInfo* p = userOperator(recv, "operator[]")) {
            out = callFromNative(p, recv, {key});
            return Status::Ok;
        }
        if (isVector(*this, recv) && key.isNumber())
            return vectorAt(*this, recv, static_cast<int64_t>(key.num()), out) ? Status::Ok
                                                                               : raise(f, "list index out of bounds");
        return raise(f, "%s", key.isNumber() ? "cannot read from list" : "bad index");
    }
    if (const List* l = recv.list(); l->role() == List::kVars && key.isString()) {
        const Value owner = l->viewOwner();
        return getField(f, owner, key.str(), out);
    }
    int64_t pos;
    Status s = listIndex(*this, f, recv.list(), key, pos, false);
    if (s != Status::Ok) return s;
    if (pos >= 0)
        out = recv.list()->at(static_cast<uint32_t>(pos));
    else if (recv.list()->contentsView())
        return raise(f, "bad index");
    else
        out = recv.list()->assocGet(key);
    return Status::Ok;
}

Status Interp::elemStore(Frame& f, const Value& recv, const Value& key, Value v) {
    if (!recv.isList()) {
        if (Value at; pointed(recv)) {
            if (Status s = derefFully(f, recv, at); s != Status::Ok) return s;
            return elemStore(f, at, key, std::move(v));
        }
        if (ProcInfo* p = userOperator(recv, "operator[]=")) {
            callFromNative(p, recv, {key, std::move(v)});
            return Status::Ok;
        }
        if (isVector(*this, recv) && key.isNumber())
            return vectorPut(*this, f, recv, static_cast<int64_t>(key.num()), v);
        return raise(f, "%s", key.isNumber() ? "cannot write to indexed value in this type of list" : "bad index");
    }
    List* l = recv.list();
    if (l->role() == List::kVars) return setVarsEntry(f, l, key, std::move(v));
    if (l->role() == List::kUnique)
        return raise(f, "%s", key.isNumber() ? "cannot write to indexed value in this type of list" : "bad index");
    int64_t pos;
    Status s = listIndex(*this, f, l, key, pos, true);
    if (s != Status::Ok) return s;
    if (l->contentsView() && pos < 0) return raise(f, "bad index");
    if (l->role() == List::kOverlays || l->role() == List::kVerbs || l->contentsView())
        return raise(f, "cannot write to indexed value in this type of list");
    if (pos >= 0)
        listPut(*this, l, static_cast<uint32_t>(pos), std::move(v));
    else if (l->role() == List::kAlist)
        alistSet(l, key, std::move(v));
    else
        l->assocSet(key, std::move(v));
    return Status::Ok;
}

uint8_t Interp::nameTraits(const DmString* name) const {
    const auto& nm = prog.nm;
    uint8_t t = NT_KNOWN;
    if (!name) return t;
    if (name->id() != 0xffffff) t |= NT_KEYED;  // the names the engine made for itself share one id
    if (prog.staticNames.count(name)) t |= NT_STATIC;
    if (name == nm.loc || name == nm.x || name == nm.y || name == nm.z || name == nm.type) t |= NT_COMPUTED;
    // getField's and setField's own cases for a var that has a slot.
    if (isLazyListName(name) || name == nm.appearance || name == nm.group || name == nm.color || name == nm.transform)
        return t;
    t |= NT_READ;
    if (name != nm.key && name != nm.ckey && name != nm.tag && !visualVarKind(name->view())) t |= NT_WRITE;
    return t;
}

bool Interp::siteSlot(const Datum* d, const VRNode& n) {
    if (d->type() == n.cacheType) return true;
    if (!n.traits) n.traits = nameTraits(n.name);
    const ObjType* t = d->type();
    if (!(n.traits & NT_READ) || !(t->vmTraits & TT_SLOTS)) return false;
    if (t->vmIndex != d->vmFlags) return false;  // a turf in the middle of being made another
    if (n.traits & NT_STATIC)
        for (const auto& e : prog.types[d->vmFlags]->statics)
            if (e.first == n.name) return false;
    // Types of one family keep it in one slot, and the slot's key says whether this type is of the family.
    uint16_t slot = n.cacheSlot;
    if (!(n.traits & NT_KEYED) || slot >= t->slotCount() || t->keyAt(slot) != n.name->id()) {
        slot = t->slotOf(n.name);
        if (slot == ObjType::kNoSlot) return false;
    }
    n.cacheType = t;
    n.cacheSlot = slot;
    return true;
}

bool Interp::computedVar(Datum* d, const VRNode& n, Value& out) {
    const auto& nm = prog.nm;
    const uint8_t t = prog.typeTraits[d->vmFlags];
    if (n.name == nm.type) {
        if (!(t & TT_TYPE)) return false;
        out = typeValue(static_cast<int>(d->vmFlags));
    } else if (n.name == nm.loc) {
        if (!(t & TT_LOC)) return false;
        Datum* at = static_cast<Atom*>(d)->loc;
        out = at ? Value::of(at) : Value();
    } else {
        if (!(t & TT_COORDS)) return false;
        int x, y, z;
        coordsOf(static_cast<Atom*>(d), x, y, z);
        out = num(n.name == nm.x ? x : n.name == nm.y ? y : z);
    }
    return true;
}

Status Interp::siteFieldMiss(Frame& f, const Value& recv, const VRNode& n, Value& out) {
    if (recv.isHeap() && !recv.isString()) {
        if (recv.isList()) {
            if (n.name == prog.nm.len) {
                out = num(recv.list()->size());
                return Status::Ok;
            }
        } else if (Datum* d = recv.datum(); !d->frozen()) {
            if (n.traits & NT_COMPUTED && computedVar(d, n, out)) return Status::Ok;
            if (siteSlot(d, n)) {
                const Value* v = d->at(n.cacheSlot, n.hint);
                out = v ? *v : d->get(n.cacheSlot);
                return Status::Ok;
            }
            if (n.traits & NT_COMPUTED && computedVar(d, n, out)) return Status::Ok;
        }
    }
    const Value held = recv;  // recv may be the frame's own register
    return getField(f, held, n.name, out);
}

Status Interp::siteStore(Frame& f, const Value& recv, const VRNode& n, Value v) {
    const Value held = recv;
    if (held.isHeap() && !held.isString() && !held.isList())
        if (Datum* d = held.datum(); !d->frozen() && siteSlot(d, n) && (n.traits & NT_WRITE)) {
            d->set(n.cacheSlot, std::move(v));
            return Status::Ok;
        }
    return setField(f, held, n.name, std::move(v));
}

// The receiver of a var, when it is a place of the frame that holds one; else null.
static const Value* heldReceiver(const Code& c, Frame& f, const VRNode& n) {
    if (!n.name) return nullptr;
    const VRNode& b = c.vr[static_cast<size_t>(n.sub)];
    const Value* at = b.kind == VK::Src                              ? &f.src
                      : b.kind == VK::Local && b.idx < localCount(f) ? &f.slots()[b.idx]
                      : b.kind == VK::Arg && b.idx < argSlots(f)     ? &f.slots()[localCount(f) + b.idx]
                                                                     : nullptr;
    return at && !at->isNull() ? at : nullptr;
}

// f.cached = *at. The value is held meanwhile, as what the register lets go of may run a Del().
static void registerFrom(Frame& f, const Value* at) {
    if (f.cached.identical(*at)) return;
    const Value recv(*at);
    f.cached = recv;
}

Status Interp::loadRef(Frame& f, const Code& c, int32_t node, Value& out) {
    const VRNode& n = c.vr[static_cast<size_t>(node)];
    switch (n.kind) {
        case VK::Usr: out = f.usr; return Status::Ok;
        case VK::Src: out = f.src; return Status::Ok;
        case VK::Dot: out = f.dot; return Status::Ok;
        case VK::ChainRecv: out = receiverOf(f); return Status::Ok;
        case VK::Arg: out = n.idx < argSlots(f) ? f.slots()[localCount(f) + n.idx] : Value(); return Status::Ok;
        case VK::Local:
            if (n.idx >= localCount(f)) return defect(f, "local slot %u out of range", n.idx);
            out = f.slots()[n.idx];
            return Status::Ok;
        case VK::Global:
            out = size_t(globalSlot(n.idx)) < globals.size() ? globals[size_t(globalSlot(n.idx))] : Value();
            return Status::Ok;
        case VK::NullLit: out = Value(); return Status::Ok;
        case VK::ElemIdx: out = f.elemIdx; return Status::Ok;
        case VK::ElemLvalue: {
            if (f.cached.isList()) return elemLoad(f, f.cached, f.elemIdx, out);
            const Value recv = receiverOf(f), key = f.elemIdx;
            return elemLoad(f, recv, key, out);
        }
        case VK::BareMember: out = receiverOf(f); return Status::Ok;
        case VK::BareField: {
            const Value& at = f.cached.isNull() ? f.src : f.cached;
            if (at.isHeap()) return siteField(f, at, n, out);
            Value recv = receiverOf(f);
            if (recv.isNull())
                return raise(f, "Cannot read null.%s", n.name ? std::string(n.name->view()).c_str() : "?");
            return getField(f, recv, n.name, out);
        }
        case VK::Field: {
            if (const Value* at = heldReceiver(c, f, n)) {
                registerFrom(f, at);
                return siteField(f, f.cached, n, out);
            }
            Value recv;
            Status s = loadRef(f, c, n.sub, recv);
            if (s != Status::Ok) return s;
            if (!n.name) {  // before a member call: the receiver itself
                f.cached = recv;
                out = std::move(recv);
                return Status::Ok;
            }
            if (recv.isNull())
                return raise(f, "Cannot read null.%s", n.name ? std::string(n.name->view()).c_str() : "?");
            f.cached = recv;
            return siteField(f, recv, n, out);
        }
        default: return loadRare(f, c, n, out);
    }
}

// The kinds a proc seldom reads, kept out of the way of the others.
Status Interp::loadRare(Frame& f, const Code& c, const VRNode& n, Value& out) {
    switch (n.kind) {
        case VK::WorldVal: out = world(); return Status::Ok;
        case VK::ArgsList: out = argsListOf(f); return Status::Ok;
        case VK::Initial: {
            if (n.sub >= 0) {
                if (c.vr[static_cast<size_t>(n.sub)].kind == VK::ElemLvalue && f.cached.isList() &&
                    f.cached.list()->role() == List::kVars && f.elemIdx.isString())
                    return initialOf(f, f.cached.list()->viewOwner(), f.elemIdx.str(), out);
                return loadRef(f, c, n.sub, out);
            }
            Value recv = receiverOf(f);
            return initialOf(f, recv, n.name, out);
        }
        case VK::InitialOf: {
            Value recv;
            Status s = loadRef(f, c, n.sub, recv);
            if (s != Status::Ok) return s;
            f.cached = recv;
            return initialOf(f, recv, n.name, out);
        }
        case VK::IsSaved: {
            bool saved = false;
            if (n.sub < 0)
                saved = n.name && isSavedVar(receiverOf(f), n.name);
            else if (c.vr[static_cast<size_t>(n.sub)].kind == VK::ElemLvalue && f.cached.isList() &&
                     f.cached.list()->role() == List::kVars && f.elemIdx.isString())
                saved = isSavedVar(f.cached.list()->viewOwner(), f.elemIdx.str());
            out = num(saved);
            return Status::Ok;
        }
        case VK::IsSavedOf: {
            Value recv;
            Status s = loadRef(f, c, n.sub, recv);
            if (s != Status::Ok) return s;
            f.cached = recv;
            out = num(n.name && isSavedVar(recv, n.name));
            return Status::Ok;
        }
        case VK::AddrOf: return addrOf(f, c, n, out);
        case VK::Then: {
            Value recv;
            Status s = loadRef(f, c, n.sub, recv);
            if (s != Status::Ok) return s;
            setReceiver(f, recv);
            return loadRef(f, c, static_cast<int32_t>(n.idx), out);
        }
        case VK::Deref: {
            Value p;
            Status s = loadRef(f, c, n.sub, p);
            if (s != Status::Ok) return s;
            return derefLoad(f, p, out);
        }
        case VK::Callee: out = calleeOf(n.idx == 0xfff1 ? &f : f.caller ? f.caller : f.traceParent); return Status::Ok;
        default: break;
    }
    return defect(f, "unsupported var-ref (kind %d, base %#x)", int(n.kind), n.idx);
}

Status Interp::storeRef(Frame& f, const Code& c, int32_t node, Value v) {
    const VRNode& n = c.vr[static_cast<size_t>(node)];
    switch (n.kind) {
        case VK::Usr: f.usr = std::move(v); return Status::Ok;
        case VK::Src: f.src = std::move(v); return Status::Ok;
        case VK::Dot: f.dot = std::move(v); return Status::Ok;
        case VK::ChainRecv: setReceiver(f, v); return Status::Ok;
        case VK::ElemIdx: f.elemIdx = std::move(v); return Status::Ok;
        case VK::Arg:
            if (n.idx < argSlots(f)) f.slots()[localCount(f) + n.idx] = std::move(v);
            if (!f.argsList.isNull()) [[unlikely]]
                argStored(f, n.idx);
            return Status::Ok;
        case VK::Local:
            if (n.idx >= localCount(f)) return defect(f, "local slot %u out of range", n.idx);
            f.slots()[n.idx] = std::move(v);
            return Status::Ok;
        case VK::Global:
            if (size_t(globalSlot(n.idx)) >= globals.size()) globals.resize(size_t(globalSlot(n.idx)) + 1);
            globals[size_t(globalSlot(n.idx))] = std::move(v);
            return Status::Ok;
        case VK::ElemLvalue: {
            if (f.cached.isList()) return elemStore(f, f.cached, f.elemIdx, std::move(v));
            const Value recv = receiverOf(f), key = f.elemIdx;
            return elemStore(f, recv, key, std::move(v));
        }
        case VK::BareField: {
            const Value& at = f.cached.isNull() ? f.src : f.cached;
            if (at.isHeap()) return siteStore(f, at, n, std::move(v));
            Value recv = receiverOf(f);
            return setField(f, recv, n.name, std::move(v));
        }
        case VK::Field: {
            if (const Value* at = heldReceiver(c, f, n)) {
                registerFrom(f, at);
                return siteStore(f, f.cached, n, std::move(v));
            }
            Value recv;
            Status s = loadRef(f, c, n.sub, recv);
            if (s != Status::Ok) return s;
            if (recv.isNull())
                return raise(f, "Cannot modify null.%s.", n.name ? std::string(n.name->view()).c_str() : "?");
            f.cached = recv;
            return siteStore(f, recv, n, std::move(v));
        }
        case VK::Then: {
            Value recv;
            Status s = loadRef(f, c, n.sub, recv);
            if (s != Status::Ok) return s;
            setReceiver(f, recv);
            return storeRef(f, c, static_cast<int32_t>(n.idx), std::move(v));
        }
        case VK::ArgsList:
        case VK::Callee:
        case VK::WorldVal: return raise(f, "writing to read-only variable");
        case VK::Deref: {
            Value p;
            Status s = loadRef(f, c, n.sub, p);
            if (s != Status::Ok) return s;
            return derefStore(f, p, std::move(v));
        }
        default: break;
    }
    return defect(f, "unsupported var-ref store (kind %d, base %#x)", int(n.kind), n.idx);
}

}  // namespace within::vm
