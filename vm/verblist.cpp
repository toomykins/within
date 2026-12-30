// `verbs` of an atom or a client: a set of proc paths, the latest added first, that starts as what its type has; and
// `new path(loc, name, desc)`, which adds one under a name of its own.
#include <algorithm>

#include "opcodes.h"
#include "ops.h"

namespace within::vm {

namespace {

constexpr Tag kProcPath = Tag(0x26);

bool addVerb(List* l, const Value& v) {
    if (v.tag() != kProcPath) return false;
    if (std::none_of(l->begin(), l->end(), [&](const Value& e) { return e.identical(v); })) l->insert(0, v);
    return true;
}

}  // namespace

void Interp::fillVerbs(List* l, int type) const {
    l->setRole(List::kVerbs);
    for (uint32_t id : prog.typeVerbs(type)) l->append(Value::immediate(kProcPath, id));
}

List* Interp::verbsListOf(const Value& v) const {
    if (!v.isHeap() || v.isString() || v.isList()) return nullptr;
    const Datum* d = v.datum();
    const uint16_t slot = d->type()->slotOf(prog.nm.verbs);
    if (slot == ObjType::kNoSlot) return nullptr;
    const Value l = d->get(slot);
    return l.isList() && l.list()->role() == List::kVerbs ? l.list() : nullptr;
}

ProcInfo* Interp::grantedVerb(const Value& v, const DmString* name) const {
    const List* l = verbsListOf(v);
    if (!l) return nullptr;
    for (const DmString* ProcInfo::* by : {&ProcInfo::name, &ProcInfo::leaf})
        for (const Value& e : *l)
            if (ProcInfo* p = prog.procAt(e.immediateId()); p && p->*by == name) return p;
    return nullptr;
}

Status newVerb(Interp& in, Frame& f, const Value& path, const Value& loc, const Value& name, const Value& desc) {
    ProcInfo* p = in.prog.procAt(path.immediateId());
    if (!p) return in.raise(f, "bad proc");
    p = in.prog.renamedVerb(p, name.isString() ? name.str() : nullptr, desc.isString() ? desc.str() : nullptr);
    Value made = Value::immediate(kProcPath, p->gid);
    if (!loc.isNull()) {
        if (!in.atomOf(loc) && loc.tag() != Tag::Client) return in.raise(f, "Invalid location in new/verb(location).");
        Value l;
        if (Status s = in.getField(f, loc, in.prog.nm.verbs, l); s != Status::Ok) return s;
        if (l.isList()) addVerb(l.list(), made);
    }
    f.push(std::move(made));
    return Status::Ok;
}

Status verbsAdd(Interp& in, Frame& f, List* l, const Value& v) {
    const std::vector<Value> vs = v.isList() ? std::vector<Value>(v.list()->begin(), v.list()->end()) : std::vector{v};
    for (const Value& e : vs)
        if (!addVerb(l, e)) return in.raise(f, "wrong type of value for list");
    return Status::Ok;
}

}  // namespace within::vm
