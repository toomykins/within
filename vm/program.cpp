#include "program.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/devenv.h"
#include "opcodes.h"
#include "ops.h"
#include "dmb/rsc.h"

namespace within::vm {

namespace {

// Engine-owned text (var names the engine declares, defaults it supplies) takes no string id, so it never
// shifts the `\ref` of a runtime string, which is observable.
const DmString* pin(Heap& h, std::string_view s) { return h.strings().pinEngine(s); }

constexpr uint32_t kBaseLo = 0xffcd, kBaseHi = 0xfff1;
bool isBaseTag(uint32_t w) { return w >= kBaseLo && w <= kBaseHi; }

std::string stripProcSuffix(std::string rest) {
    for (const char* suf : {"/proc", "/verb", "/proc/final", "/verb/final"}) {
        size_t n = std::strlen(suf);
        if (rest.size() >= n && rest.compare(rest.size() - n, n, suf) == 0) {
            rest.resize(rest.size() - n);
            break;
        }
    }
    return rest;
}

}  // namespace

Program::Program(Heap& h, const dmb::Dmb& d) : heap(h), dmb(d) {
    if (!d.sourcePath.empty()) {
        std::string base = d.sourcePath.substr(0, d.sourcePath.rfind('.'));
        std::string rerr;
        rsc = dmb::Rsc::load(base + ".rsc", &rerr);  // a world with no resources has nothing to fail over
        if (rsc)
            for (const dmb::RscResource& r : rsc->resources) {
                rscById_.emplace(r.resId, r.ordinal);
                rscByName_.emplace(r.name, r.ordinal);
            }
    }
    for (size_t i = 0; i < d.resourceRefs.size(); ++i) refById_.emplace(d.resourceRefs[i].resId, uint32_t(i));
    // Strings keep their file ids (docs/ARCHITECTURE.md, "Strings"). Code strings are the id space bytecode uses.
    size_t n = d.codeStringsSize();
    codeStr.assign(n, nullptr);
    for (size_t i = 0; i < n; ++i) {
        std::string s = d.codeStrings(i);
        codeStr[i] = heap.strings().loadPinned(static_cast<uint32_t>(i), s);
    }
    uint32_t nextId = static_cast<uint32_t>(n);
    for (uint32_t i = 0; i < 5; ++i) heap.strings().loadPinned(nextId++, std::string("\x01reserved") + char('0' + i));
    // And one per distinct proc name with an underscore: the compiler stores "do_it" and the engine makes the display
    // text "do it" at load.
    {
        std::unordered_map<std::string, bool> seenNames;
        for (const dmb::Proc& dp : d.procs) {
            size_t slash = dp.path.rfind('/');
            std::string pn = slash == std::string::npos ? dp.path : dp.path.substr(slash + 1);
            // A trailing underscore leaves display text ("log") the table already holds.
            if (pn.find('_') == std::string::npos || pn.back() == '_' || pn.rfind("operator", 0) == 0) continue;
            if (seenNames.emplace(pn, true).second) heap.strings().loadPinned(nextId++, "\x01display " + pn);
        }
    }

    // Types, parent first.
    size_t nt = d.types.size();
    types.resize(nt);
    std::vector<uint8_t> state(nt, 0);
    for (size_t i = 0; i < nt; ++i) typeIdx_.emplace(d.typePath(d.types[i]), static_cast<int>(i));
    {  // the engine's own types come first: a compiled default may name one
        auto t = std::make_unique<TypeInfo>();
        t->path = "/__pointer";
        t->ot = std::make_unique<ObjType>(nullptr);
        t->pathStr = Value::of(const_cast<DmString*>(pin(heap, t->path)));
        for (const char* v : {"o", "n", "k", "s"})
            t->ot->declare(Value::of(const_cast<DmString*>(pin(heap, v))), Value());
        types.push_back(std::move(t));
        ptrType = static_cast<int>(types.size() - 1);
        auto sv = std::make_unique<TypeInfo>();
        sv->path = "/savefile";
        sv->ot = std::make_unique<ObjType>(nullptr);
        sv->pathStr = Value::of(const_cast<DmString*>(pin(heap, sv->path)));
        for (const char* v : {"name", "dir"}) sv->ot->declare(Value::of(const_cast<DmString*>(pin(heap, v))), Value());
        sv->ot->declare(Value::of(const_cast<DmString*>(pin(heap, "cd"))),
                        Value::of(const_cast<DmString*>(pin(heap, "/"))));
        sv->tag = Tag::Savefile;
        types.push_back(std::move(sv));
        saveType = static_cast<int>(types.size() - 1);
        auto ft = std::make_unique<TypeInfo>();
        ft->path = "/__filter";
        ft->ot = std::make_unique<ObjType>(nullptr);
        ft->pathStr = Value::of(const_cast<DmString*>(pin(heap, ft->path)));
        for (const char* v : {"p", "id"}) ft->ot->declare(Value::of(const_cast<DmString*>(pin(heap, v))), Value());
        types.push_back(std::move(ft));
        filterType = static_cast<int>(types.size() - 1);
        typeIdx_.emplace("/savefile", saveType);
    }
    auto build = [&](auto&& self, size_t i) -> void {
        if (state[i] == 2) return;
        state[i] = 1;
        const dmb::Type& t = d.types[i];
        int parent = (t.parentRef == 0xffff || t.parentRef >= nt) ? -1 : static_cast<int>(t.parentRef);
        if (parent >= 0 && parent != static_cast<int>(i) && state[parent] == 0) self(self, parent);
        if (parent >= 0 && state[parent] != 2) parent = -1;  // a cycle: cut it
        auto ti = std::make_unique<TypeInfo>();
        ti->path = d.typePath(t);
        ti->parent = parent;
        ti->kind = t.kind;
        ti->ot = std::make_unique<ObjType>(parent >= 0 ? types[parent]->ot.get() : nullptr);
        ti->pathStr = Value::of(const_cast<DmString*>(pin(heap, ti->path)));
        TypeInfo* pi = parent >= 0 ? types[parent].get() : nullptr;
        declareVars(static_cast<int>(i), *ti, pi);  // before any child copies this type's defaults
        types[i] = std::move(ti);
        state[i] = 2;
    };
    for (size_t i = 0; i < nt; ++i) build(build, i);
    for (size_t i = 0; i < nt; ++i) typeIdx_.emplace(types[i]->path, static_cast<int>(i));

    // Procs: owner from the path.
    procs.reserve(d.procs.size());
    for (size_t i = 0; i < d.procs.size(); ++i) {
        const dmb::Proc& dp = d.procs[i];
        auto p = std::make_unique<ProcInfo>();
        p->gid = static_cast<uint32_t>(i);
        p->d = &dp;
        p->path = dp.path;
        // `/`, `/=` and the like end the paths of the procs that define them.
        size_t slash = dp.path.rfind("/operator/");
        if (slash == std::string::npos) slash = dp.path.rfind('/');
        std::string leaf = slash == std::string::npos ? dp.path : dp.path.substr(slash + 1);
        std::string rest = slash == std::string::npos ? "" : stripProcSuffix(dp.path.substr(0, slash));
        p->isVerb = dp.path.find("/verb/") != std::string::npos;
        p->ofIcon = dp.path.rfind("/icon/proc/", 0) == 0;
        p->typePath = rest;
        // Calls name a proc by its NameRef code string, so key on that; a path-derived name is the fallback.
        p->name = codeString(dp.nameRef);
        {
            Value nv = Value::of(const_cast<DmString*>(pin(heap, leaf)));
            p->leaf = nv.str();
            nv.releaseBits();  // keep one reference for good: a name must outlive its owner table
        }
        if (!p->name) p->name = p->leaf;
        p->nargs = static_cast<uint32_t>(dp.args.size());
        p->nlocals = static_cast<uint32_t>(dp.locals.size());
        p->waitfor = !dp.noWaitFor;
        if (!rest.empty()) {
            auto it = typeIdx_.find(rest);
            int ti;
            if (it == typeIdx_.end()) {
                auto t = std::make_unique<TypeInfo>();
                t->path = rest;
                t->ot = std::make_unique<ObjType>(nullptr);
                t->pathStr = Value::of(const_cast<DmString*>(pin(heap, rest)));
                types.push_back(std::move(t));
                ti = static_cast<int>(types.size() - 1);
                typeIdx_.emplace(rest, ti);
            } else {
                ti = it->second;
            }
            p->ownerType = ti;
            if (leaf == "Del") types[ti]->hasDel = true;
        } else {
            globalProcs_.emplace(p->name, p.get());
        }
        procs.push_back(std::move(p));
    }
    declareProcs();
    for (auto& p : procs)
        if (p->path == "/world/New") worldNew_ = p.get();
    // A type inherits a Del override.
    for (auto& t : types) {
        for (int c = t->parent; c >= 0 && !t->hasDel; c = types[c]->parent)
            if (types[c]->hasDel) t->hasDel = true;
    }
    for (auto& t : types) t->ot->vmHandlesZero = t->hasDel;
    for (auto& t : types)
        for (int c = static_cast<int>(&t - &types[0]); c >= 0; c = types[static_cast<size_t>(c)]->parent) {
            const std::string& path = types[static_cast<size_t>(c)]->path;
            if (path == "/mob") {
                t->tag = Tag::Mob;
                break;
            }
            if (path == "/obj" || path == "/atom/movable") {
                t->tag = Tag::Obj;
                break;
            }
            if (path == "/image") {  // /mutable_appearance inherits it
                t->tag = Tag::Image;
                break;
            }
            if (path == "/area") {
                t->tag = Tag::Area;
                break;
            }
            if (path == "/turf") {
                t->tag = Tag::Turf;
                break;
            }
        }
    // A damaged file may name a type otherwise than its parents make it: what its objects are is what counts.
    for (auto& t : types) {
        const uint8_t kind = t->tag == Tag::Turf   ? 1
                             : t->tag == Tag::Area ? 2
                             : t->tag == Tag::Obj  ? 3
                             : t->tag == Tag::Mob  ? 4
                                                   : 0;
        if (t->atomKind == kind || (t->atomKind > 2 && kind > 2)) continue;
        t->atomKind = kind;
        t->movable = kind > 2;
    }
    nm = Names{pin(heap, "name"),
               pin(heap, "loc"),
               pin(heap, "contents"),
               pin(heap, "x"),
               pin(heap, "y"),
               pin(heap, "z"),
               pin(heap, "density"),
               pin(heap, "dir"),
               pin(heap, "overlays"),
               pin(heap, "underlays"),
               pin(heap, "vis_contents"),
               pin(heap, "vis_locs"),
               pin(heap, "verbs"),
               pin(heap, "type"),
               pin(heap, "parent_type"),
               pin(heap, "tag"),
               pin(heap, "vars"),
               pin(heap, "icon_size"),
               pin(heap, "view"),
               pin(heap, "transform"),
               pin(heap, "filters"),
               pin(heap, "appearance"),
               pin(heap, "key"),
               pin(heap, "ckey"),
               pin(heap, "screen"),
               pin(heap, "images"),
               pin(heap, "color"),
               pin(heap, "alpha"),
               pin(heap, "group"),
               pin(heap, "len"),
               heap.strings().find("time"),
               heap.strings().find("tick_usage"),
               heap.strings().find("tick_lag"),
               heap.strings().find("timeofday"),
               heap.strings().find("operator\"\"")};
    if (nm.toText)
        for (size_t i = 0; i < types.size(); ++i) types[i]->textProc = findProc(static_cast<int>(i), nm.toText);
    int goff = 0, gwc = 0;
    if (d.globalInit(&goff, &gwc)) globalInit_ = thunkProc(goff, gwc);

    {
        matrixType = typeByPath("/matrix");
        alistType = typeByPath("/alist");
        ownTransforms();
        calleeType = typeByPath("/callee");
        if (calleeType < 0) {
            auto ct = std::make_unique<TypeInfo>();
            ct->path = "/callee";
            ct->ot = std::make_unique<ObjType>(nullptr);
            ct->pathStr = Value::of(const_cast<DmString*>(pin(heap, ct->path)));
            types.push_back(std::move(ct));
            calleeType = static_cast<int>(types.size() - 1);
            typeIdx_.emplace("/callee", calleeType);
        }
        vectorType = typeByPath("/vector");
        if (vectorType < 0) {  // vector(x, y, z), which a compiled type table does not always carry
            auto vt = std::make_unique<TypeInfo>();
            vt->path = "/vector";
            vt->ot = std::make_unique<ObjType>(nullptr);
            vt->pathStr = Value::of(const_cast<DmString*>(pin(heap, vt->path)));
            types.push_back(std::move(vt));
            vectorType = static_cast<int>(types.size() - 1);
            typeIdx_.emplace("/vector", vectorType);
        }
        pixlocType = typeByPath("/pixloc");
        if (pixlocType < 0) {
            auto pt = std::make_unique<TypeInfo>();
            pt->path = "/pixloc";
            pt->ot = std::make_unique<ObjType>(nullptr);
            pt->pathStr = Value::of(const_cast<DmString*>(pin(heap, pt->path)));
            for (const char* v : {"x", "y", "z"})
                pt->ot->declare(Value::of(const_cast<DmString*>(pin(heap, v))), Value::number(0));
            types.push_back(std::move(pt));
            pixlocType = static_cast<int>(types.size() - 1);
            typeIdx_.emplace("/pixloc", pixlocType);
        }
        // The compiled type declares none of its components; len is how many there are (2 or 3).
        for (const char* v : {"x", "y", "z"})
            types[size_t(vectorType)]->ot->declare(Value::of(const_cast<DmString*>(pin(heap, v))), Value::number(0));
        types[size_t(vectorType)]->ot->declare(Value::of(const_cast<DmString*>(pin(heap, "len"))), Value::number(2));
    }
    for (auto& t : types)
        if (t->ot) t->ot->seal();
    findTraits();
    numberTypes();
    keepFound_ = types.size() < size_t(1) << 21;
    d.dropResident();  // loading touched every page; code is paged back in as procs are decoded
}

namespace {

bool startsWithSeg(const std::string& p, const char* seg) {
    size_t n = std::strlen(seg);
    return p.compare(0, n, seg) == 0 && (p.size() == n || p[n] == '/');
}

}  // namespace

// Numbers the types so that each comes right before its descendants.
void Program::numberTypes() {
    const size_t n = types.size();
    std::vector<std::vector<uint32_t>> below(n + 1);  // the last: those without a parent
    for (size_t i = 0; i < n; ++i) below[types[i]->parent < 0 ? n : size_t(types[i]->parent)].push_back(uint32_t(i));
    spans_.assign(n, {});
    std::vector<uint32_t> order, open(below[n].rbegin(), below[n].rend());
    while (!open.empty()) {
        const uint32_t t = open.back();
        open.pop_back();
        spans_[t] = {uint32_t(order.size()), 1};
        order.push_back(t);
        open.insert(open.end(), below[t].rbegin(), below[t].rend());
    }
    for (size_t k = order.size(); k-- > 0;)
        if (const int p = types[order[k]]->parent; p >= 0) spans_[size_t(p)].count += spans_[order[k]].count;
}

std::vector<std::string> Program::paramNames(const ProcInfo& p) const {
    if (!p.d) return {};
    return dmb.procArgNames(*p.d);
}

// A resource value is an immediate of tag 0x0c holding its place in the world's resource table, the ordinal the
// wire names it by; its bytes are the .rsc record with the same id.
Value Program::resourceValue(uint32_t resId) const {
    auto it = refById_.find(resId);
    return it == refById_.end() ? Value() : Value::immediate(Tag(0x0c), it->second);
}
Value Program::resourceByName(std::string_view name) const {
    auto it = rscByName_.find(std::string(name));
    return it == rscByName_.end() ? Value() : resourceValue(rsc->resources[size_t(it->second)].resId);
}
const dmb::RscResource* Program::resourceOf(const Value& v) const {
    if (static_cast<uint8_t>(v.tag()) != 0x0c || v.isHeap() || !rsc) return nullptr;
    uint32_t i = v.immediateId();
    if (i >= dmb.resourceRefs.size()) return nullptr;
    auto it = rscById_.find(dmb.resourceRefs[i].resId);
    return it == rscById_.end() ? nullptr : &rsc->resources[size_t(it->second)];
}

// A compiled `transform = matrix(...)` rides the type's record. One /matrix for each type is enough: reads get copies.
void Program::ownTransforms() {
    const DmString* tn = heap.strings().find("transform");
    if (!tn || matrixType < 0 || !dmb.typeTableTrusted() || dmb.appearances.size() != dmb.types.size()) return;
    static const std::vector<float> kIdentity{1, 0, 0, 0, 1, 0};
    for (size_t i = 0; i < dmb.appearances.size(); ++i) {
        TypeInfo& ti = *types[i];
        const uint16_t slot = ti.ot->slotOf(tn);
        if (slot == ObjType::kNoSlot) continue;
        const std::vector<float>& m = dmb.appearances[i].transform;
        Value v;  // the record is flattened: a subtype without one has dropped its parent's
        if (!m.empty() && m != kIdentity) {
            v = heap.newDatum(types[size_t(matrixType)]->ot.get());
            v.datum()->vmFlags = uint32_t(matrixType);
            v.datum()->vmAux = 1;  // not one the world made
            for (int k = 0; k < 6; ++k)
                if (const DmString* n = heap.strings().find(std::string(1, char('a' + k))))
                    if (const uint16_t s = v.datum()->type()->slotOf(n); s != ObjType::kNoSlot)
                        v.datum()->set(s, Value::number(m[size_t(k)]));
        }
        if (ti.atomRooted || ti.visFamily == kVisImage)
            ti.ot->setDefault(slot, std::move(v));
        else if (!v.isNull())  // a /mutable_appearance starts without it
            ti.named.emplace_back(slot, std::move(v));
    }
}

// /file, /list, `/T{var = value}` and the built-in classes.
static bool isPathConst(uint8_t tag) { return (tag >= 0x27 && tag <= 0x29) || tag == 0x59; }

// What a pushed constant that is neither null, number nor text stands for.
Value Program::constantFor(uint8_t tag, uint32_t ref) const {
    auto type = [&](int64_t t) {
        return t < 0 || size_t(t) >= types.size() ? Value()
                                                  : Value::immediate(Tag::DatumType, static_cast<uint32_t>(t));
    };
    switch (tag) {
        case 0x20:
        case 0x09:
        case 0x0a:
        case 0x0b:
        case 0x3f:
        case 0x59:  // a built-in class such as /pixloc
            return ref < dmb.types.size() ? type(ref) : Value();
        case 0x3b:  // the /client type constant, as istype() compares against it
            return type(typeByPath("/client"));
        case 0x0c:  // a resource literal: ref indexes the resource-reference table
            return ref < dmb.resourceRefs.size() ? resourceValue(dmb.resourceRefs[ref].resId) : Value();
        case 0x26: {  // a proc path, by its place in the global proc table
            const int body = procForGlobal(ref);
            return body < 0 ? Value() : Value::immediate(Tag(0x26), static_cast<uint32_t>(body));
        }
        case 0x24: return type(saveType);
        case 0x08: {
            const auto& me = dmb.mobEnum();
            return ref < me.size() ? type(me[ref]) : Value();
        }
        // No other tag stands for a value of its own: an object's would be taken for a pointer.
        default: return isPathConst(tag) || Tag(tag) == Tag::World ? Value::immediate(Tag(tag), ref) : Value();
    }
}

Value Program::defaultFor(const dmb::TypeVar& v) {
    using dmb::VarKind;
    switch (v.kind) {
        case VarKind::Number: return Value::number(v.num);
        case VarKind::String: return Value::of(const_cast<DmString*>(pin(heap, v.str)));
        case VarKind::TypePath:
            if (v.typeOrd >= 0 && size_t(v.typeOrd) < dmb.types.size())
                return Value::immediate(Tag::DatumType, static_cast<uint32_t>(v.typeOrd));
            return Value();
        case VarKind::BuiltinPath: {
            int t = typeByPath(v.str);
            return t < 0 ? Value() : Value::immediate(Tag::DatumType, static_cast<uint32_t>(t));
        }
        case VarKind::ProcPath: return constantFor(v.tag, v.rawVal);
        case VarKind::Resource:
            return v.resIdx >= 0 && size_t(v.resIdx) < dmb.resourceRefs.size()
                       ? resourceValue(dmb.resourceRefs[size_t(v.resIdx)].resId)
                       : Value();
        case VarKind::Other: return isPathConst(v.tag) ? constantFor(v.tag, v.rawVal) : Value();
        default: return Value();  // null, list (built per instance)
    }
}

// Vars the engine itself gives every datum of a family, declared before the compiled ones so a slot is stable down the
// whole chain and release order follows declaration order.
void Program::declareVars(int ord, TypeInfo& ti, const TypeInfo* parent) {
    ObjType& ot = *ti.ot;
    const std::string& path = ti.path;
    const dmb::Type* rec = static_cast<size_t>(ord) < dmb.types.size() ? &dmb.types[static_cast<size_t>(ord)] : nullptr;
    ti.atomRooted = startsWithSeg(path, "/atom") || startsWithSeg(path, "/area") || startsWithSeg(path, "/turf") ||
                    startsWithSeg(path, "/obj") || startsWithSeg(path, "/mob");
    ti.movable = startsWithSeg(path, "/obj") || startsWithSeg(path, "/mob") || startsWithSeg(path, "/atom/movable");
    ti.atomKind = startsWithSeg(path, "/turf")           ? 1
                  : startsWithSeg(path, "/area")         ? 2
                  : startsWithSeg(path, "/obj")          ? 3
                  : startsWithSeg(path, "/mob")          ? 4
                  : startsWithSeg(path, "/atom/movable") ? 3
                                                         : 0;
    ti.dirRule = ti.atomKind == 3 || ti.atomKind == 4                                          ? 1
                 : ti.atomKind == 1 || ti.atomKind == 2                                        ? 3
                 : startsWithSeg(path, "/image") || startsWithSeg(path, "/mutable_appearance") ? 2
                                                                                               : 0;
    ti.visFamily = ti.movable                                   ? kVisMovable
                   : ti.dirRule == 3 || ti.atomRooted           ? kVisFixed
                   : startsWithSeg(path, "/mutable_appearance") ? kVisMutable
                   : ti.dirRule == 2                            ? kVisImage
                                                                : kVisNone;
    if (parent) {
        if (ti.visFamily == kVisNone) ti.visFamily = parent->visFamily;
        ti.named = parent->named;
        if (ti.dirRule == 0) ti.dirRule = parent->dirRule;
        if (ti.atomKind == 0) ti.atomKind = parent->atomKind;
        ti.atomRooted = ti.atomRooted || parent->atomRooted;
        ti.movable = ti.movable || parent->movable;
    }

    auto dn = [&](std::string_view n, Value v = Value()) {
        Value nv = Value::of(const_cast<DmString*>(pin(heap, n)));
        if (!ti.named.empty()) {
            const uint16_t slot = ot.slotOf(nv.str());
            for (auto& e : ti.named)
                if (e.first == slot) {
                    e.second = std::move(v);
                    return;
                }
        }
        ot.declare(nv, std::move(v));
    };
    auto numv = [](double d) { return Value::number(static_cast<float>(d)); };
    if (path == "/datum") dn("tag");
    if (path == "/atom" || path == "/image" || path == "/mutable_appearance") {
        dn("name", Value::of(const_cast<DmString*>(pin(heap, ""))));
        for (const char* n : {"desc", "text", "suffix", "icon", "icon_state", "color", "maptext", "transform",
                              "screen_loc", "render_source", "render_target", "particles", "filters", "appearance"})
            dn(n);
        dn("dir", numv(2));
        for (const char* n :
             {"density",      "opacity",          "luminosity", "plane",      "pixel_x",        "pixel_y",
              "pixel_w",      "pixel_z",          "icon_w",     "icon_z",     "blend_mode",     "appearance_flags",
              "invisibility", "infra_luminosity", "maptext_x",  "maptext_y",  "vis_flags",      "step_x",
              "step_y",       "bound_x",          "bound_y",    "glide_size", "mouse_drop_zone"})
            dn(n, numv(0));
        for (const char* n : {"mouse_drag_pointer", "mouse_over_pointer"}) dn(n);
        dn("mouse_drop_pointer", path == "/mutable_appearance" ? Value() : numv(1));
        dn("mouse_opacity", numv(1));
        dn("layer", numv(rec && !std::isnan(rec->layer) ? double(rec->layer) : 2.0));
        dn("alpha", numv(255));
        dn("maptext_width", numv(32));
        dn("maptext_height", numv(32));
        dn("bound_width", numv(dmb.iconSize()));
        dn("bound_height", numv(dmb.iconSize()));
        dn("step_size", numv(dmb.iconSize()));
        dn("animate_movement", numv(1));
        dn("gender", Value::of(const_cast<DmString*>(pin(heap, "neuter"))));
        dn("override", numv(0));
        for (const char* n : {"overlays", "underlays", "vis_contents", "vis_locs", "verbs"}) dn(n);
    }
    // A movable type's own animate_movement: the compiler keeps it in bits 14-15 of the type record's flags word,
    // rotated (1 is 0, 2 is 1, 3 is 2, 0 is 3), not among the var inits.
    if (ti.movable && rec && rec->kind == 0x01) {
        ti.animMove = uint8_t(((rec->apprFlags >> 14) + 1) & 3);
        if (ti.animMove != (parent ? parent->animMove : 1)) dn("animate_movement", numv(ti.animMove));
    } else if (parent) {
        ti.animMove = parent->animMove;
    }
    if (path == "/world") {  // the engine's own defaults; the compiled /world overrides them
        dn("view", numv(5));
        dn("icon_size", numv(32));
        for (const char* n : {"hub", "hub_password", "status", "host", "address"}) dn(n);
        for (const char* n : {"version", "map_format", "movement_mode", "game_state", "internet_address"})
            dn(n, numv(0));
        dn("sleep_offline", numv(dmb.sleepOffline ? 1 : 0));
        dn("visibility", numv(1));
        dn("cache_lifespan", numv(30));
        dn("loop_checks", numv(1));
        for (const char* n : {"params", "vars"}) dn(n);
    }
    if (path == "/image") { dn("loc"); }
    if (path == "/mob") {
        for (const char* n : {"key", "ckey", "client", "group"}) dn(n);
        dn("sight", numv(0));
        dn("see_in_dark", numv(2));
        dn("see_invisible", numv(0));
        dn("see_infrared", numv(0));
        dn("lazy_eye", numv(0));
    }
    if (path == "/pixloc") {
        for (const char* n : {"x", "y", "z"}) dn(n, numv(0));
    }
    if (path == "/client") {
        for (const char* n : {"mob",
                              "eye",
                              "key",
                              "ckey",
                              "address",
                              "computer_id",
                              "connection",
                              "inactivity",
                              "view",
                              "screen",
                              "images",
                              "statobj",
                              "statpanel",
                              "perspective",
                              "gender",
                              "control_freak",
                              "default_verb_category",
                              "show_map",
                              "tick_lag",
                              "fps",
                              "dir",
                              "lazy_eye",
                              "byond_version",
                              "byond_build",
                              "script",
                              "command_text",
                              "authenticate",
                              "preload_rsc",
                              "show_verb_panel",
                              "view_size",
                              "mouse_pointer_icon",
                              "verbs",
                              "color",
                              "bounds",
                              "visibility",
                              "view_cur",
                              "virtual_eye",
                              "edge_limit",
                              "command_prompt",
                              "CGI",
                              "bound_x",
                              "bound_y",
                              "bound_width",
                              "bound_height"})
            dn(n);
        for (const char* n : {"pixel_x", "pixel_y", "pixel_w", "pixel_z", "glide_size", "pixel_step_size",
                              "perspective", "control_freak", "tick_lag", "fps", "inactivity", "timezone"})
            dn(n, numv(0));
        for (const char* n : {"show_popup_menus", "preload_rsc", "authenticate", "show_map", "show_verb_panel", "dir"})
            dn(n, numv(1));
        dn("gender", Value::of(const_cast<DmString*>(pin(heap, "neuter"))));
    }

    if (parent) ti.statics = parent->statics, ti.consts = parent->consts, ti.temps = parent->temps;
    for (const dmb::VarDecl& vd : dmb.typeVarDecls(ord)) {
        if ((vd.flags & dmb::kVarDeclConst) && !vd.name.empty()) ti.consts.push_back(pin(heap, vd.name));
        if ((vd.flags & dmb::kVarDeclTmp) && !vd.name.empty()) ti.temps.push_back(pin(heap, vd.name));
        if (!(vd.flags & dmb::kVarDeclGlobal) || vd.name.empty()) continue;
        const DmString* vn = pin(heap, vd.name);
        bool replaced = false;
        for (auto& st : ti.statics)
            if (st.first == vn) {
                st.second = static_cast<uint32_t>(vd.slot);
                replaced = true;
            }
        if (!replaced) ti.statics.emplace_back(vn, static_cast<uint32_t>(vd.slot));
    }

    if (!rec) return;
    // The compiled type record's own fused fields. An atom's name is the leaf the compiler stored; a datum's
    // record holds the type's leaf, not a name value.
    if (ti.atomRooted) {
        // A type that sets name = "" stores an empty name, which must not fall through to its parent's.
        if (dmb.typeNameSet(*rec)) dn("name", Value::of(const_cast<DmString*>(pin(heap, dmb.typeName(*rec)))));
        if (dmb.typeDescSet(*rec)) dn("desc", Value::of(const_cast<DmString*>(pin(heap, dmb.typeDesc(*rec)))));
        // A compiled luminosity is shifted into the flags without a bound: what overflows lands on the gender and the
        // drop zone.
        int lumOver = 0;
        if (float lum = 0; dmb.appearances.size() == dmb.types.size() &&
                           dmb.appearances[static_cast<size_t>(ord)].varNum("luminosity", &lum) && lum > 7)
            lumOver = int(lum) >> 3 & 7;
        if (rec->kind == 0x01 && dmb.typeTableTrusted()) {
            // The record is flattened: a subtype carries its parents' values, so each is written outright.
            if (rec->maptextRef != 0xffff)
                dn("maptext", Value::of(const_cast<DmString*>(pin(heap, dmb.typeMaptext(*rec)))));
            if (rec->suffixRef != 0xffff)
                dn("suffix", Value::of(const_cast<DmString*>(pin(heap, dmb.typeSuffix(*rec)))));
            dn("maptext_width", numv(rec->maptextW));
            dn("maptext_height", numv(rec->maptextH));
            dn("maptext_x", numv(rec->maptextX));
            dn("maptext_y", numv(rec->maptextY));
            static const char* const kGender[4] = {"neuter", "male", "female", "plural"};
            dn("gender", Value::of(const_cast<DmString*>(pin(heap, kGender[(rec->gender | lumOver) & 3]))));
            dn("appearance_flags", numv(rec->appearanceFlags));
        }
        if (!std::isnan(rec->layer)) dn("layer", numv(rec->layer));
        if (size_t(ord) < dmb.appearances.size()) {
            uint32_t ri = dmb.appearances[size_t(ord)].iconResIndex;
            if (ri != 0xffff && ri < dmb.resourceRefs.size()) dn("icon", resourceValue(dmb.resourceRefs[ri].resId));
        }
        std::string is = dmb.typeIconState(*rec);
        if (!is.empty()) dn("icon_state", Value::of(const_cast<DmString*>(pin(heap, is))));
        if (std::string tx; dmb.typeText(*rec, &tx)) dn("text", Value::of(const_cast<DmString*>(pin(heap, tx))));
        bool seed = dmb.typeTableTrusted();
        if (ti.movable || seed) {
            if (rec->apprFlags & 0x02)
                dn("density", numv(1));
            else if (seed)
                dn("density", numv(0));
            if (rec->apprFlags & 0x01)
                dn("opacity", numv(1));
            else if (seed)
                dn("opacity", numv(0));
            if (seed) dn("mouse_drop_zone", numv((rec->apprFlags >> 8 | lumOver >> 2) & 1));
            int lum = (rec->apprFlags >> 3) & 7;
            if (lum || seed) dn("luminosity", numv(lum));
        }
        if (seed && dmb::legalTypeDir(rec->dir)) dn("dir", numv(rec->dir));
        if (seed) {
            if (const dmb::MobVars* mv = dmb.mobVarsFor(ord)) {
                dn("sight", numv(mv->sight));
                dn("see_in_dark", numv(mv->seeInDark));
                dn("see_invisible", numv(mv->seeInvisible));
            }
        }
    }
    auto setLive = [&](uint16_t slot, Value v) {
        if (slot == ObjType::kNoSlot) return;
        Value named = ti.namedAt(slot);
        std::erase_if(ti.named, [&](const auto& e) { return e.first == slot; });
        if (!named.identical(v)) ti.named.emplace_back(slot, std::move(named));
        ot.setDefault(slot, std::move(v));
    };
    auto slotNamed = [&](const char* n) {
        const DmString* s = heap.strings().find(n);
        return s ? ot.slotOf(s) : ObjType::kNoSlot;
    };
    // Declares a compiled visual var with the value the type names, and notes what an instance stores for it.
    auto declareLook = [&](std::string_view name, const Value& v) {
        dn(name, v);
        const int kind = ti.visFamily ? visualVarKind(name) : 0;
        if (!kind || name == "dir" || name == "gender") return;
        Value live = v;
        coerceVisual(nullptr, heap, kind, ti.visFamily, live);
        setLive(ot.slotOf(heap.strings().find(name)), live);
        if (int a = name == "color" ? textAlpha(v) : -1; a >= 0) setLive(slotNamed("alpha"), numv(a));
    };
    auto declareBounds = [&](std::string_view name, const Value& v) {  // one name for four vars
        if (!ti.movable || name != "bounds") return false;
        const std::array<int, 4> box = boundsOf(v, dmb.iconSize());
        const char* const sides[4] = {"bound_x", "bound_y", "bound_width", "bound_height"};
        for (int k = 0; k < 4; ++k) dn(sides[k], numv(box[size_t(k)]));
        return true;
    };
    // Appearance vars the compiler folded into the type record (alpha = 128, color = "#f00", ...).
    if (ti.atomRooted && dmb.typeTableTrusted() && dmb.appearances.size() == dmb.types.size()) {
        const dmb::Appearance& ap = dmb.appearances[static_cast<size_t>(ord)];
        // The record is flattened. An iconless subtype (e.g. a map holder)
        // must clear its parent's icon, or the HUD draws the parent's default sprite.
        if (ap.hasAppearance && ap.iconResIndex == 0xffff)
            dn("icon");
        else if (ap.hasAppearance && ap.iconResIndex < dmb.resourceRefs.size())
            dn("icon", Value::immediate(Tag(kResourceTag), ap.iconResIndex));
    }
    if (dmb.typeTableTrusted() && dmb.appearances.size() == dmb.types.size()) {
        // mouse_opacity rides the record's flag bits, not its var list: 0 and 2 are the type's own, 1 is the default.
        if (ti.atomRooted && dmb.appearances[static_cast<size_t>(ord)].mouseOpacityBits != 0)
            dn("mouse_opacity", numv(dmb.appearances[static_cast<size_t>(ord)].mouseOpacity()));
        for (const dmb::ApprVar& av : dmb.appearances[static_cast<size_t>(ord)].vars) {
            if (av.name.empty()) continue;
            Value dv;  // null
            if (av.tag == 0x2a)
                dv = numv(av.num);
            else if (av.tag == 0x06)
                dv = Value::of(const_cast<DmString*>(pin(heap, av.str)));
            else if (av.tag == 0x0c)
                dv = Value::immediate(Tag(kResourceTag), uint32_t(av.num));
            else if (av.tag != 0x00)
                continue;
            if (!declareBounds(av.name, dv)) declareLook(av.name, dv);
        }
    }
    if (parent) ti.plan = parent->plan;
    // A compiled `color = list(20 numbers)` rides the record as a payload: each instance starts with its own list of
    // it, as DM gives it. A subtype's record is flattened, so one without a matrix drops the one it inherited.
    if (ti.atomRooted) {
        const uint16_t cslot = slotNamed("color"), aslot = slotNamed("alpha");
        if (cslot != ObjType::kNoSlot) {
            std::erase_if(ti.plan, [&](const InitStep& st) { return st.kind == InitStep::Floats && st.slot == cslot; });
            if (dmb.typeTableTrusted() && dmb.appearances.size() == dmb.types.size() &&
                !dmb.appearances[static_cast<size_t>(ord)].colorMatrix.empty()) {
                std::vector<float> m = dmb.appearances[static_cast<size_t>(ord)].colorMatrix;
                ti.colorMatrix = std::make_shared<const std::vector<float>>(m);
                float alpha = aslot != ObjType::kNoSlot ? numOf(ot.defaultAt(aslot)) : 255.0f;
                if (alpha != 255 && m.size() == 20) {  // the matrix takes the alpha in
                    m[12] = m[13] = m[14] = 0;
                    m[15] = alpha / 255.0f;
                    setLive(aslot, numv(255));
                }
                setLive(cslot, ti.namedAt(cslot));
                InitStep st{InitStep::Floats, cslot, 0, nullptr, {}, nullptr};
                st.nums = std::make_shared<const std::vector<float>>(std::move(m));
                ti.plan.push_back(std::move(st));
            }
        }
    }
    if (path == "/client")  // the HUD and the private images are lists from the start
        for (const char* n : {"screen", "images"})
            if (const DmString* ns = heap.strings().find(n))
                if (uint16_t sl = ot.slotOf(ns); sl != ObjType::kNoSlot)
                    ti.plan.push_back(InitStep{InitStep::List, sl, 0, nullptr, {}});

    // Compiled var-init entries, const overrides, then the init thunk: the order applyVarInits walks.
    std::vector<std::pair<uint16_t, bool>> own;  // slot, redeclared as a list
    bool inheritedThunk;
    auto declareEntry = [&](const dmb::TypeVar& v) {
        if (v.name.empty()) return;
        Value nv = Value::of(const_cast<DmString*>(pin(heap, v.name)));
        bool inheritedSlot = ot.slotOf(nv.str()) != ObjType::kNoSlot;
        Value dv = defaultFor(v);
        if (declareBounds(v.name, dv)) return;
        declareLook(v.name, dv);
        const uint16_t slot = ot.slotOf(nv.str());
        const bool listy = v.kind == dmb::VarKind::List;
        if (listy) ti.plan.push_back(InitStep{InitStep::List, slot, 0, nullptr, {}});
        // A subtype's value for an inherited var is written after the ancestors' init thunks, not before.
        if (!listy && inheritedSlot && inheritedThunk) {
            InitStep st{InitStep::Set, slot, 0, nullptr, ot.defaultAt(slot)};
            ti.plan.push_back(std::move(st));
        }
        own.emplace_back(slot, listy);
    };
    size_t inherited = ti.plan.size();
    inheritedThunk = false;
    for (const InitStep& st : ti.plan) inheritedThunk = inheritedThunk || st.kind == InitStep::Thunk;
    for (const dmb::TypeVar* v : dmb.typeVarInits(ord)) declareEntry(*v);
    for (const dmb::TypeVar& v : dmb.typeConstOverrides(ord)) declareEntry(v);
    // An own non-list default for a slot cancels the list step inherited for it.
    if (inherited && !own.empty()) {
        std::vector<InitStep> kept;
        for (size_t k = 0; k < ti.plan.size(); ++k) {
            const InitStep& st = ti.plan[k];
            bool dropped = false;
            if (k < inherited && st.kind != InitStep::Thunk)
                for (auto& o : own)
                    if (o.first == st.slot && !o.second) dropped = true;
            if (!dropped) kept.push_back(st);
        }
        ti.plan = std::move(kept);
    }
    int off = 0, wc = 0;
    if (dmb.initThunk(ord, &off, &wc))
        if (ProcInfo* th = thunkProc(off, wc)) ti.plan.push_back(InitStep{InitStep::Thunk, 0, 0, th, {}});
}

ProcInfo* Program::thunkProc(int off, int wc) {
    if (off < 0 || wc <= 0) return nullptr;
    int key = off * 7919 + wc;
    auto it = thunks_.find(key);
    if (it != thunks_.end()) return it->second;
    int ww = dmb.wide ? 4 : 2;
    if (size_t(off) + size_t(wc) * size_t(ww) > dmb.raw().size()) return nullptr;
    auto dp = std::make_unique<dmb::Proc>();
    dp->bcOff = static_cast<size_t>(off);
    dp->bcLen = static_cast<size_t>(wc) * static_cast<size_t>(ww);
    dp->wordBytes = ww;
    // A stream that does not frame cleanly is never run (an Unknown would abort it midway).
    for (const auto& in : dmb.instrs(*dp))
        if (in.unknown) {
            thunks_[key] = nullptr;
            return nullptr;
        }
    auto p = std::make_unique<ProcInfo>();
    p->gid = 0xffffffffu;
    p->d = dp.get();
    p->path = "(init)";
    p->name = pin(heap, "(init)");
    ProcInfo* raw = p.get();
    thunkDmb_.push_back(std::move(dp));
    thunkStore_.push_back(std::move(p));
    thunks_[key] = raw;
    return raw;
}

const std::string& Program::resourceName(uint32_t ref) {
    static const std::string none;
    if (!resNamesLoaded_) {
        resNamesLoaded_ = true;
        std::string p = dmb.sourcePath;
        size_t dot = p.rfind('.');
        if (!p.empty() && dot != std::string::npos) {
            std::string err;
            if (auto file = dmb::Rsc::load(p.substr(0, dot) + ".rsc", &err))
                for (const auto& r : file->resources) resNames_.emplace(r.resId, r.name);
        }
    }
    if (ref >= kFileBase && ref < kIconCacheBase)
        return ref - kFileBase < fileNames_.size() ? fileNames_[ref - kFileBase] : none;
    if (ref >= dmb.resourceRefs.size()) return none;
    auto it = resNames_.find(dmb.resourceRefs[ref].resId);
    return it == resNames_.end() ? none : it->second;
}

Value Program::fileValue(const std::string& path) {
    auto it = fileIds_.find(path);
    if (it == fileIds_.end()) {
        it = fileIds_.emplace(path, kFileBase + static_cast<uint32_t>(fileNames_.size())).first;
        fileNames_.push_back(path);
    }
    return Value::immediate(Tag(kResourceTag), it->second);
}

bool Program::resourceIsIcon(uint32_t ref) {
    if (ref >= kIconCacheBase) return true;
    const std::string& n = resourceName(ref);
    size_t dot = n.rfind('.');
    if (dot == std::string::npos) return false;
    std::string ext;
    for (size_t i = dot + 1; i < n.size(); ++i)
        ext += static_cast<char>(std::tolower(static_cast<unsigned char>(n[i])));
    return ext == "dmi" || ext == "png" || ext == "bmp" || ext == "gif" || ext == "jpg" || ext == "jpeg";
}

void Program::seedGlobals(std::vector<Value>& globals) {
    using dmb::VarKind;
    const auto& vi = dmb.varInits;
    if (globals.size() < vi.size()) globals.resize(vi.size());
    for (size_t slot = 0; slot < vi.size(); ++slot) {
        const dmb::TypeVar& v = vi[slot];
        if (v.name.empty()) continue;
        if (v.kind == VarKind::List) {
            globals[slot] = heap.newList();
        } else if (v.tag == uint8_t(kGlobalVarsTag)) {
            const auto of = dmb.globalVarList();
            Value l = heap.newList(uint32_t(of.size()));
            for (const auto& g : of) {
                const DmString* name = pin(heap, vi[g.entry].name);
                globalNamed.emplace(name, g);
                l.list()->append(Value::of(const_cast<DmString*>(name)));
            }
            l.list()->setView(List::kVars, Value::immediate(kGlobalVarsTag, 0));
            globals[slot] = std::move(l);
        } else {
            globals[slot] = defaultFor(v);
        }
    }
}

int Program::typeByPath(std::string_view path) const {
    auto it = typeIdx_.find(std::string(path));
    return it == typeIdx_.end() ? -1 : it->second;
}

int Program::procByPath(std::string_view path) const {
    if (procIdx_.empty())
        for (size_t k = 0; k < procs.size(); ++k) procIdx_.emplace(procs[k]->path, static_cast<int>(k));
    auto it = procIdx_.find(path);
    return it == procIdx_.end() ? -1 : it->second;
}

void Program::findTraits() {
    const int client = typeByPath("/client"), world = typeByPath("/world");
    typeTraits.assign(types.size(), 0);
    for (size_t i = 0; i < types.size(); ++i) {
        const TypeInfo& ti = *types[i];
        for (const auto& e : ti.statics) staticNames.insert(e.first);
        const int t = static_cast<int>(i);
        bool own = isOwnType(static_cast<uint32_t>(i)) || t == vectorType || t == pixlocType || t == calleeType;
        for (int c = t; c >= 0 && !own; c = types[size_t(c)]->parent) own = c == client || c == world;
        if (own) continue;
        auto has = [&](const DmString* n) { return ti.ot->slotOf(n) != ObjType::kNoSlot; };
        uint8_t& tr = typeTraits[i];
        tr = TT_SLOTS;
        if (!has(nm.type)) tr |= TT_TYPE;
        if (!ti.atomRooted || !ti.atomKind) continue;
        if (!has(nm.loc)) tr |= TT_LOC;
        if (!has(nm.x) && !has(nm.y) && !has(nm.z)) tr |= TT_COORDS;
    }
    for (size_t i = 0; i < types.size(); ++i) {
        types[i]->ot->vmIndex = static_cast<uint32_t>(i);
        types[i]->ot->vmTraits = typeTraits[i];
    }
}

void Program::declareProcs() {
    // Only the first definition says `verb` or `proc`; an override (`/obj/a/b/foo()`) is what it overrides.
    for (auto& p : procs)
        if (p->ownerType >= 0 && p->isVerb) types[size_t(p->ownerType)]->verbLeaves[p->leaf] = p.get();
    std::vector<ProcInfo*> overrides;
    for (auto& p : procs) {
        if (p->ownerType < 0 || p->isVerb || p->path.find("/proc/") != std::string::npos) continue;
        int t = p->ownerType;
        while (t >= 0 && !types[size_t(t)]->verbLeaves.count(p->leaf)) t = types[size_t(t)]->parent;
        if (t >= 0) overrides.push_back(p.get());
    }
    for (ProcInfo* p : overrides) p->isVerb = true;
    for (auto& p : procs) {
        if (p->ownerType < 0) continue;
        TypeInfo& ti = *types[size_t(p->ownerType)];
        // Verbs and procs are looked up apart: both may carry the same `set name`, and the call says which it means.
        auto ins = (p->isVerb ? ti.verbs : ti.procs).emplace(p->name, p.get());
        if (!ins.second) {  // defined again (another file): the later body runs first and `..()` reaches the earlier
            if (ins.first->second->leaf == p->leaf) p->prevBody = ins.first->second;
            ins.first->second = p.get();
        }
        (p->isVerb ? ti.verbLeaves : ti.procLeaves)[p->leaf] = p.get();
        if (p->isVerb) ti.ownVerbs.push_back(p->gid);
    }
    for (auto& t : types) std::reverse(t->ownVerbs.begin(), t->ownVerbs.end());
}

std::vector<uint32_t> Program::typeVerbs(int type) const {
    std::vector<uint32_t> ids;
    for (int t = type; t >= 0; t = types[size_t(t)]->parent)
        ids.insert(ids.end(), types[size_t(t)]->ownVerbs.begin(), types[size_t(t)]->ownVerbs.end());
    return ids;
}

std::string Program::procText(const ProcInfo& p, bool desc) const {
    return p.d && !p.renamed ? dmb.procSetting(p.d->gid, desc) : std::string();
}

std::string Program::descOf(const ProcInfo& p) const {
    return p.renamed ? std::string(p.desc->view()) : procText(p, true);
}

std::string Program::categoryOf(const ProcInfo& p) const { return procText(p.renamed ? *p.renamed : p, false); }

ProcInfo* Program::renamedVerb(ProcInfo* from, const DmString* name, const DmString* desc) {
    ProcInfo* base = from->renamed ? procs[from->renamed->gid].get() : from;
    name = pin(heap, name ? name->view() : from->name->view());
    desc = pin(heap, desc ? std::string(desc->view()) : descOf(*from));
    if (name == base->name && desc->view() == descOf(*base)) return base;
    ProcInfo*& made = renamedBy_[{base->gid, name, desc}];
    if (made) return made;
    auto p = std::make_unique<ProcInfo>();
    p->gid = static_cast<uint32_t>(procs.size() + renamedVerbs.size());
    p->d = base->d;
    p->path = base->path;
    p->typePath = base->typePath;
    p->ownerType = base->ownerType;
    p->name = name;
    p->desc = desc;
    p->leaf = base->leaf;
    p->nargs = base->nargs;
    p->nlocals = base->nlocals;
    p->waitfor = base->waitfor;
    p->isVerb = base->isVerb;
    p->prevBody = base->prevBody;
    p->renamed = base;
    made = p.get();
    renamedVerbs.push_back(std::move(p));
    return made;
}

ProcInfo* Program::findProcSlow(int type, const DmString* name, uint64_t key) const {
    ProcInfo* p = nullptr;
    for (int t = type; t >= 0 && !p; t = types[t]->parent)
        if (auto it = types[t]->procs.find(name); it != types[t]->procs.end()) p = it->second;
    if (keepFound_ && type >= 0) found_[(key ^ key >> 43 ^ key >> 13) & (kFound - 1)] = {key, p};
    return p;
}

ProcInfo* Program::findVerb(int type, const DmString* name) const {
    for (int t = type; t >= 0; t = types[t]->parent) {
        auto it = types[t]->verbs.find(name);
        if (it != types[t]->verbs.end()) return it->second;
    }
    return nullptr;
}

ProcInfo* Program::findCallable(int type, const DmString* name) const {
    using Table = std::unordered_map<const DmString*, ProcInfo*> TypeInfo::*;
    for (Table tab : {&TypeInfo::verbs, &TypeInfo::verbLeaves, &TypeInfo::procs, &TypeInfo::procLeaves})
        for (int t = type; t >= 0; t = types[t]->parent) {
            auto& m = types[t].get()->*tab;
            if (auto it = m.find(name); it != m.end()) return it->second;
        }
    return nullptr;
}

ProcInfo* Program::findParentProc(const ProcInfo* from) const {
    const auto find = [&]() -> ProcInfo* {
        if (from->ownerType < 0) return nullptr;
        if (from->prevBody) return from->prevBody;
        if (from->isVerb)
            for (int t = types[from->ownerType]->parent; t >= 0; t = types[t]->parent)
                if (auto it = types[t]->verbLeaves.find(from->leaf); it != types[t]->verbLeaves.end())
                    return it->second;
        return findProc(types[from->ownerType]->parent, from->name);
    };
    if (!from) return nullptr;
    ProcInfo* p = find();
    if (keepFound_) from->parent = p, from->parentKnown = true;  // the tables of procs are complete
    return p;
}

// The name a global proc table index carries. That index space counts every descriptor, built-in procs without a
// body included, so it is not the index of a body.
const DmString* Program::globalProcName(uint32_t gid) const {
    if (gid < gidNames_.size() && gidNames_[gid].first) return gidNames_[gid].second;
    const DmString* n = nullptr;
    if (auto r = dmb.procByGlobalIndex(static_cast<int>(gid))) n = heap.strings().find(r->second);
    if (!n && gid < procs.size()) n = procs[gid]->name;
    if (gid < 1u << 22) {
        if (gid >= gidNames_.size()) gidNames_.resize(gid + 1);
        gidNames_[gid] = {true, n};
    }
    return n;
}

// The body behind a global proc table index (what a proc-path constant carries), -1 for a builtin or no match.
int Program::procForGlobal(uint32_t gid) const {
    const auto& all = dmb.procs;
    auto it = std::lower_bound(all.begin(), all.end(), gid, [](const dmb::Proc& p, uint32_t g) { return p.gid < g; });
    if (it == all.end() || it->gid != gid) {  // one of the engine's own: the world's by that path, if it has one
        const auto r = dmb.procByGlobalIndex(static_cast<int>(gid));
        it = r ? std::find_if(all.begin(), all.end(), [&](const dmb::Proc& p) { return p.path == r->first; })
               : all.end();
    }
    return it == all.end() ? -1 : static_cast<int>(it - all.begin());
}

ProcInfo* Program::globalProc(const DmString* name) const {
    auto it = globalProcs_.find(name);
    return it == globalProcs_.end() ? nullptr : it->second;
}

std::string Program::builtinName(uint32_t procRef) const {
    auto r = dmb.procByGlobalIndex(static_cast<int>(procRef));
    if (!r) return {};
    return r->first + "|" + r->second;
}

const Code& Program::code(ProcInfo& p) {
    if (!p.code) p.code = decode(p);
    return *p.code;
}

// ---------------------------------------------------------------------------------------------------
// Decoding
// ---------------------------------------------------------------------------------------------------

namespace {

struct Decoder {
    Program& prog;
    ProcInfo& proc;
    Code& out;
    std::vector<int32_t> wordToIdx;
    bool noName = false;  // a ref read since it was cleared has a name the file does not hold

    // A var name from the code-string table. An id the table does not hold leaves the node unnamed; the debug switch
    // says which proc and which id. A field id that would fall in the 0xffcd..0xfff1 window of base tags carries 0x10
    // in its top byte, so the name is the low 24 bits.
    const DmString* nameStr(uint32_t id) {
        id &= 0xffffff;
        const DmString* s = prog.codeString(id);
        if (!s && devEnv("WITHIN_DEBUG_REF"))
            std::fprintf(stderr, "code string %u of %zu missing in %s\n", id, prog.codeStr.size(), proc.path.c_str());
        noName |= !s;
        return s;
    }

    int32_t newNode(VK k, uint32_t idx = 0) {
        VRNode n;
        n.kind = k;
        n.idx = idx;
        out.vr.push_back(n);
        return static_cast<int32_t>(out.vr.size() - 1);
    }

    // Parses one var-ref at w[i]; returns the node index and advances i past it. -1 on a shape this decoder
    // does not model (i is then undefined: the caller treats the whole instruction as a defect).
    int32_t parseRef(const uint32_t* w, size_t n, size_t& i) {
        if (i >= n) return -1;
        uint32_t b = w[i];
        switch (b) {
            case 0xffcd: ++i; return newNode(VK::Usr);
            case 0xffce: ++i; return newNode(VK::Src);
            case 0xffcf: ++i; return newNode(VK::ArgsList);
            case 0xffd0: ++i; return newNode(VK::Dot);
            case 0xffd8: ++i; return newNode(VK::ChainRecv);
            case 0xffd9:
            case 0xffda:
            case 0xffdb: {
                if (i + 1 >= n) return -1;
                if (b == 0xffda && w[i + 1] >= proc.nlocals + wordToIdx.size()) return -1;  // more locals than words
                int32_t r = newNode(b == 0xffd9 ? VK::Arg : b == 0xffda ? VK::Local : VK::Global, w[i + 1]);
                if (b == 0xffda) out.maxLocal = std::max(out.maxLocal, w[i + 1] + 1);
                i += 2;
                return r;
            }
            case 0xffe3: ++i; return newNode(VK::ElemIdx);
            case 0xffe4: ++i; return newNode(VK::ElemLvalue);
            case 0xffe5: ++i; return newNode(VK::WorldVal);
            case 0xffe6: ++i; return newNode(VK::NullLit);
            case 0xffdd:
            case 0xffde:
            case 0xffdf:
            case 0xffe0: {
                ++i;
                int32_t r = newNode(VK::BareMember, b);
                out.vr[r].memberTag = static_cast<uint8_t>(b - 0xffdd);
                return r;
            }
            case 0xffdc: {
                // [0xffdc][receiver] ( [0xffdc][ref] | [0xffdc][member] )* [field]: a postfix chain. A ref after
                // a 0xffdc replaces the receiver; a plain word hops one member.
                ++i;
                int32_t sub = parseRef(w, n, i);
                if (sub < 0) return -1;
                while (i + 1 < n && w[i] == 0xffdc) {
                    if (isBaseTag(w[i + 1])) {
                        ++i;
                        sub = parseRef(w, n, i);
                        if (sub < 0) return -1;
                    } else {
                        int32_t hop = newNode(VK::Field, w[i + 1]);
                        out.vr[hop].name = nameStr(w[i + 1]);
                        out.vr[hop].sub = sub;
                        sub = hop;
                        i += 2;
                    }
                }
                if (i >= n) return -1;
                uint32_t f = w[i];
                int32_t r;
                if (f >= 0xffdd && f <= 0xffe0) {
                    ++i;
                    r = newNode(VK::Field, f);
                    out.vr[r].memberTag = static_cast<uint8_t>(f - 0xffdd);
                } else if (f == 0xffef && i + 1 < n && !isBaseTag(w[i + 1])) {  // &recv.field
                    int32_t fld = newNode(VK::Field, w[i + 1]);
                    out.vr[fld].name = nameStr(w[i + 1]);
                    out.vr[fld].sub = sub;
                    i += 2;
                    r = newNode(VK::AddrOf, f);
                    out.vr[r].sub = fld;
                    return r;
                } else if ((f == 0xffe7 || f == 0xffe8) && i + 1 < n && !isBaseTag(w[i + 1])) {
                    // initial(recv.name) / issaved(recv.name)
                    r = newNode(f == 0xffe7 ? VK::InitialOf : VK::IsSavedOf, f);
                    out.vr[r].name = nameStr(w[i + 1]);
                    i += 2;
                } else if (!isBaseTag(f)) {
                    ++i;
                    r = newNode(VK::Field, f);
                    out.vr[r].name = nameStr(f);
                } else {  // any other ref, read with that receiver
                    const int32_t then = parseRef(w, n, i);
                    if (then < 0) return -1;
                    r = newNode(VK::Then, static_cast<uint32_t>(then));
                }
                out.vr[r].sub = sub;
                return r;
            }
            case 0xffe7:
            case 0xffe8: {
                ++i;
                int32_t r = newNode(b == 0xffe7 ? VK::Initial : VK::IsSaved, b);
                if (i < n && isBaseTag(w[i])) {
                    int32_t s = parseRef(w, n, i);
                    if (s < 0) return -1;
                    out.vr[r].sub = s;
                } else if (i < n) {
                    out.vr[r].name = nameStr(w[i]);
                    ++i;
                }
                return r;
            }
            case 0xfff0:
            case 0xfff1: ++i; return newNode(VK::Callee, b);
            case 0xffef:
            case 0xffd5: {  // `&sub` and `*sub`: a base and a recursive sub-ref
                ++i;
                int32_t sub = parseRef(w, n, i);
                if (sub < 0) return -1;
                int32_t r = newNode(b == 0xffef ? VK::AddrOf : VK::Deref, b);
                out.vr[r].sub = sub;
                return r;
            }
            default:
                if (!isBaseTag(b)) {
                    ++i;
                    int32_t r = newNode(VK::BareField, b);
                    out.vr[r].name = nameStr(b);
                    return r;
                }
                return -1;
        }
    }

    // The var-ref that fills o[from, to); an Unsupported node for a shape this decoder does not model or a var name the
    // file does not hold.
    int32_t refOf(const dmb::Instr& in, size_t from, size_t to) {
        const auto& o = in.operands;
        size_t i = from;
        noName = false;
        const int32_t r = parseRef(o.data(), to, i);
        if (r >= 0 && i == to && !noName) return r;
        if (devEnv("WITHIN_DEBUG_REF")) {
            std::fprintf(stderr, "unmodelled ref in %s op %#x:", proc.path.c_str(), in.op);
            for (uint32_t w : o) std::fprintf(stderr, " %x", w);
            std::fprintf(stderr, "\n");
        }
        out.defect = true;
        return newNode(VK::Unsupported, o.empty() ? 0 : o[0]);
    }

    static size_t operandsNeeded(uint16_t op) {
        switch (op) {
            case OP_JZ:
            case OP_CALL:
            case OP_MEMBERCALLK:
            case OP_MEMBERCALL: return 2;
            case OP_JMP:
            case OP_JT:
            case OP_JF:
            case OP_JMPLOOP:
            case OP_JTL:
            case OP_JFL:
            case OP_OR:
            case OP_AND:
            case OP_SPAWN:
            case 0x13d:
            case 0x13e:
            case 0x12c:
            case 0x12e:
            case 0x12f:
            case 0x79:
            case 0xb1:
            case OP_PUSHI16:
            case OP_PUSHK:
            case OP_FORRANGE:
            case OP_FORSTEP:
            case OP_CALL1C:
            case OP_SWITCH: return 1;
            default: return 0;
        }
    }

    uint64_t constBits(const std::vector<uint32_t>& ops) {
        uint32_t tag = ops[0] & 0xff;
        uint32_t ref = ops.size() > 1 ? ((ops[0] >> 8) << 16 | ops[1]) : 0;
        switch (tag) {
            case 0x00: return 0;
            case 0x2a: {
                uint32_t bits = ops.size() > 2 ? (ops[1] << 16 | ops[2]) : 0;
                return Value::number(std::bit_cast<float>(bits)).bits();
            }
            case 0x06: {
                const DmString* s = nameStr(ref);
                if (!s) return 0;
                Value v = Value::of(const_cast<DmString*>(s));  // the instruction keeps this reference for good
                return v.releaseBits();
            }
            default: return prog.constantFor(static_cast<uint8_t>(tag), ref).bits();
        }
    }

    bool decode(const std::vector<dmb::Instr>& src) {
        // Word pc -> instruction index, for jump targets.
        int maxPc = 0;
        for (const auto& in : src) maxPc = std::max(maxPc, in.pc);
        wordToIdx.assign(static_cast<size_t>(maxPc) + 2, -1);
        for (size_t i = 0; i < src.size(); ++i) wordToIdx[static_cast<size_t>(src[i].pc)] = static_cast<int32_t>(i);
        auto target = [&](uint32_t w) -> uint32_t {
            if (w < wordToIdx.size() && wordToIdx[w] >= 0) return static_cast<uint32_t>(wordToIdx[w]);
            return static_cast<uint32_t>(src.size());  // not an instruction boundary: the kNoTarget instruction
        };

        out.ins.reserve(src.size() + 1);
        for (const auto& in : src) {
            Ins x{};
            x.op = in.op;
            const auto& o = in.operands;
            size_t n = o.size();
            const auto unknown = [&] {
                x = Ins{};
                x.op = kOpUnknown;
                out.defect = true;
            };
            if (in.unknown || in.op >= kOpUnknown || n < operandsNeeded(in.op)) {
                unknown();
                out.ins.push_back(x);
                continue;
            }
            auto op3 = [&] {
                x.aux = static_cast<uint8_t>(std::min<size_t>(n, 0xff));
                if (n > 0) x.a = o[0];
                if (n > 1) x.b = o[1];
                if (n > 2) x.c = o[2];
            };
            switch (in.op) {
                case 0x0d:  // JZ [mode][target]
                    x.aux = static_cast<uint8_t>(std::min<uint32_t>(o[0], 0xff));
                    x.a = target(o[1]);
                    break;
                case 0x0f:
                case 0x10:
                case 0x11:
                case 0xf8:
                case 0xf9:
                case 0xfa:
                case 0xb2:
                case 0xb3:
                case 0x25:
                case 0x13d:
                case 0x13e:
                    x.a = target(o.back());
                    x.aux = static_cast<uint8_t>(std::min<size_t>(n, 0xff));
                    break;
                case 0x12c:
                case 0x12e:
                case 0x12f:  // try scope: keep the word positions, the region test is in words
                    x.a = target(o.back());
                    x.b = o.back();
                    x.c = static_cast<uint32_t>(in.pc) + 2;
                    break;
                case 0x79: {  // PICK [count] (threshold target)*count [default]
                    x.a = static_cast<uint32_t>(out.tab.size());
                    uint32_t count = o[0];
                    out.tab.push_back(count);
                    out.tab.push_back(target(o.back()));
                    if (count > (n - 1) / 2) {
                        unknown();
                        break;
                    }
                    for (uint32_t e = 0; e < count; ++e) {
                        out.tab.push_back(o[1 + 2 * e]);
                        out.tab.push_back(target(o[2 + 2 * e]));
                    }
                    break;
                }
                case 0xb1: {  // PICKPROB [n] target*n
                    x.a = static_cast<uint32_t>(out.tab.size());
                    out.tab.push_back(o[0]);
                    if (o[0] > n - 1) {
                        unknown();
                        break;
                    }
                    for (uint32_t e = 0; e < o[0]; ++e) out.tab.push_back(target(o[1 + e]));
                    break;
                }
                case 0x50: x.setK(Value::number(static_cast<float>(o[0])).bits()); break;
                case 0x60: x.setK(constBits(o)); break;
                case 0x33:
                case 0x34:
                case 0x35:
                case 0x66:
                case 0x67:
                case 0x62:
                case 0x63:
                case 0x64:
                case 0x65:
                case 0x45:
                case 0x46:
                case 0x47:
                case 0x48:
                case 0x49:
                case 0x4a:
                case 0x4b:
                case 0x4c:
                case 0x4d:
                case 0x4e:
                case 0x15a:
                case 0x177:
                case 0x17e: {
                    x.a = static_cast<uint32_t>(refOf(in, 0, n));
                    break;
                }
                case 0xfd:
                case 0xff: {  // [exit][counter var-ref]
                    x.b = target(o[0]);
                    x.a = static_cast<uint32_t>(refOf(in, 1, n));
                    break;
                }
                case 0x30:  // CALL [argc][procRef]
                    x.b = o[0];
                    x.a = o[1];
                    break;
                case 0xcd:  // CALL1C [procRef]
                    x.a = o[0];
                    x.b = 1;
                    break;
                case 0x29:
                case 0x2a: {  // MEMBERCALL recv... [procId][argc]
                    x.a = static_cast<uint32_t>(refOf(in, 0, n - 2));
                    x.b = o[n - 2];
                    x.c = o[n - 1];
                    const VRNode& nd = out.vr[x.a];
                    x.aux = nd.kind == VK::Field || nd.kind == VK::BareMember ? nd.memberTag : 0;
                    break;
                }
                case 0x78: {  // SWITCH [count] (const target)*count [default]
                    x.a = static_cast<uint32_t>(out.tab.size());
                    uint32_t count = o[0];
                    size_t i = 1;
                    out.tab.push_back(count);
                    size_t defaultAt = out.tab.size();
                    out.tab.push_back(0);
                    bool bad = false;
                    for (uint32_t e = 0; e < count && !bad; ++e) {
                        if (i >= n) {
                            bad = true;
                            break;
                        }
                        std::vector<uint32_t> k;
                        k.push_back(o[i]);
                        size_t pay = (o[i] & 0xff) == 0x2a ? 2 : 1;
                        for (size_t j = 0; j < pay; ++j) k.push_back(i + 1 + j < n ? o[i + 1 + j] : 0);
                        uint64_t bits = constBits(k);
                        i += 1 + pay;
                        if (i >= n) {
                            bad = true;
                            break;
                        }
                        out.tab.push_back(static_cast<uint32_t>(bits));
                        out.tab.push_back(static_cast<uint32_t>(bits >> 32));
                        out.tab.push_back(target(o[i]));
                        ++i;
                    }
                    out.tab[defaultAt] = target(i < n ? o[i] : 0xffffffffu);
                    if (bad) unknown();
                    break;
                }
                case 0x7a: {  // VSWITCH [nR] (lo hi target)* [nV] (const target)* [else]
                    x.a = static_cast<uint32_t>(out.tab.size());
                    size_t i = 0;
                    bool bad = false;
                    auto readConst = [&](uint64_t& bits) {
                        if (i >= n) {
                            bad = true;
                            return;
                        }
                        std::vector<uint32_t> k{o[i]};
                        size_t pay = (o[i] & 0xff) == 0x2a ? 2 : 1;
                        for (size_t j = 0; j < pay; ++j) k.push_back(i + 1 + j < n ? o[i + 1 + j] : 0);
                        bits = constBits(k);
                        i += 1 + pay;
                    };
                    auto word = [&]() -> uint32_t {
                        if (i >= n) {
                            bad = true;
                            return 0;
                        }
                        return o[i++];
                    };
                    uint32_t nr = word();
                    out.tab.push_back(nr);
                    for (uint32_t e = 0; e < nr && !bad; ++e) {
                        uint64_t lo = 0, hi = 0;
                        readConst(lo);
                        readConst(hi);
                        uint32_t tg = word();
                        for (uint64_t b : {lo, hi}) {
                            out.tab.push_back(static_cast<uint32_t>(b));
                            out.tab.push_back(static_cast<uint32_t>(b >> 32));
                        }
                        out.tab.push_back(target(tg));
                    }
                    uint32_t nv = word();
                    out.tab.push_back(nv);
                    for (uint32_t e = 0; e < nv && !bad; ++e) {
                        uint64_t k = 0;
                        readConst(k);
                        uint32_t tg = word();
                        out.tab.push_back(static_cast<uint32_t>(k));
                        out.tab.push_back(static_cast<uint32_t>(k >> 32));
                        out.tab.push_back(target(tg));
                    }
                    out.tab.push_back(target(word()));
                    if (bad) unknown();
                    break;
                }
                default: op3(); break;
            }
            out.ins.push_back(x);
        }
        Ins last{};
        last.op = kOpUnknown;
        last.aux = kNoTarget;
        out.ins.push_back(last);
        checkStack(out);
        return true;
    }
};

}  // namespace

Program::~Program() {
    for (const auto& t : types) t->named.clear();
    for (const auto& t : types) t->ot->dropDefaults();
}

std::unique_ptr<Code> Program::decode(ProcInfo& p) {
    auto c = std::make_unique<Code>();
    std::vector<dmb::Instr> src = dmb.instrs(*p.d);
    Decoder d{*this, p, *c, {}, false};
    d.decode(src);
    p.nlocals = std::max(p.nlocals, c->maxLocal);
    linkCode(*c, p, *this);
    return c;
}

}  // namespace within::vm
