// An atom's `contents` as a list: an entry put in moves there, one taken out is nowhere. No Enter, Exit, Entered or
// Exited is called, except by an area looking for a turf to put a movable on.
#include "opcodes.h"
#include "ops.h"

namespace within::vm {

namespace {

constexpr const char* kNoAppend = "cannot append to list";

// Whether `a` is `inner` or holds it at any depth.
bool holds(const Atom* a, const Atom* inner) {
    for (; inner; inner = inner->loc)
        if (inner == a) return true;
    return false;
}

std::vector<Value> entriesOf(const Value& v) {
    if (v.isList()) return {v.list()->begin(), v.list()->end()};
    return {v};
}

Status put(Interp& in, Frame& f, Atom* owner, const Value& v) {
    Atom* a = in.atomOf(v);
    const bool turf = a && a->tag() == Tag::Turf;
    if (!owner || !a || a->tag() == Tag::Area || (turf && owner->tag() != Tag::Area))
        return in.raise(f, "%s", kNoAppend);
    if (owner->tag() == Tag::Area)
        in.areaContentsOp(owner, true, {v});
    else if (!holds(a, owner))
        in.setLoc(a, owner);
    return Status::Ok;
}

void take(Interp& in, const Atom* owner, const Value& v) {
    if (Atom* a = in.atomOf(v); a && owner && a->loc == owner) in.setLoc(a, nullptr);
}

bool among(const std::vector<Value>& vs, const Value& e) {
    for (const Value& v : vs)
        if (v.identical(e)) return true;
    return false;
}

}  // namespace

Status contentsAdd(Interp& in, Frame& f, Atom* owner, const std::vector<Value>& vs) {
    for (const Value& v : vs)
        if (Status s = put(in, f, owner, v); s != Status::Ok) return s;
    return Status::Ok;
}

void contentsRemove(Interp& in, const Atom* owner, const std::vector<Value>& vs) {
    for (const Value& v : vs) take(in, owner, v);
}

// The entries know where they are. An empty list is nearly always the one read last; else the atoms are searched.
Atom* Interp::contentsOwner(const List* l) {
    if (l->role() == List::kAreaContents) return atomOf(l->viewOwner());
    for (const Value& v : *l)  // what only reaches over a turf is elsewhere
        if (const Atom* a = atomOf(v); a && a->loc && a->loc->contents.isList() && a->loc->contents.list() == l)
            return a->loc;
    auto owns = [&](HeapObject* h) {
        const auto* a = static_cast<const Atom*>(h);
        return a && !a->deleted() && a->contents.isList() && a->contents.list() == l;
    };
    if (HeapObject* h = heap.table(emptyContents_.kind).get(emptyContents_.id); owns(h)) return static_cast<Atom*>(h);
    for (Tag t : {Tag::Obj, Tag::Mob, Tag::Turf}) {
        IdTable& tab = heap.table(t);
        for (uint32_t i = 0; i < tab.bound(); ++i)
            if (HeapObject* h = tab.get(i); owns(h)) return static_cast<Atom*>(h);
    }
    return nullptr;
}

Status contentsCompound(Interp& in, Frame& f, uint16_t op, const Value& cur, const Value& rhs) {
    const Value keep = cur;
    const List* l = cur.list();
    Atom* owner = in.contentsOwner(l);
    const std::vector<Value> r = entriesOf(rhs), had(l->begin(), l->end());
    if (op == OP_ADDA) return contentsAdd(in, f, owner, r);
    if (op == 0x4b) {  // what is there already keeps its place
        for (const Value& e : r)
            if (!among(had, e))
                if (Status s = contentsAdd(in, f, owner, {e}); s != Status::Ok) return s;
        return Status::Ok;
    }
    if (!owner) return in.raise(f, "%s", op == 0x46 ? "cannot remove from list" : "special list may not be cut");
    if (op == 0x46) {
        contentsRemove(in, owner, r);
        return Status::Ok;
    }
    for (const Value& e : had)
        if (among(r, e) == (op == 0x4c)) take(in, owner, e);
    if (op == 0x4c)
        for (const Value& e : r)
            if (!among(had, e))
                if (Status s = put(in, f, owner, e); s != Status::Ok) return s;
    return Status::Ok;
}

Status contentsAssign(Interp& in, Frame& f, Atom* a, const Value& v) {
    if (v.isList() && ((a->contents.isList() && v.list() == a->contents.list()) ||
                       (v.list()->role() == List::kAreaContents && in.atomOf(v.list()->viewOwner()) == a)))
        return Status::Ok;  // contents += x stores the list it changed
    std::vector<Value> next;
    if (v.isList()) next = entriesOf(v);
    const Value now = in.contentsView(a);
    contentsRemove(in, a, entriesOf(now));
    return contentsAdd(in, f, a, next);
}

Status contentsResize(Interp& in, Frame& f, List* l, double n) {
    if (n > l->size()) return in.raise(f, "list index out of bounds");
    const uint32_t from = n < 0 ? 0 : static_cast<uint32_t>(n);
    const std::vector<Value> out(l->begin() + from, l->end());
    Atom* owner = in.contentsOwner(l);
    if (!owner) return in.raise(f, "special list may not be cut");
    contentsRemove(in, owner, out);
    return Status::Ok;
}

Status contentsMethod(Interp& in, Frame& f, std::string_view n, const Value& lv, const std::vector<Value>& args,
                      Value& out, bool& handled) {
    const Value keep = lv;
    const List* l = lv.list();
    handled = true;
    out = Value();
    if (n == "Swap") return in.raise(f, "swap not allowed for this list");
    if (n == "Add" || n == "Insert") {
        if (n == "Insert" && args.size() < 2) return in.raise(f, "not enough arguments");
        Atom* owner = in.contentsOwner(l);
        for (size_t k = n == "Insert"; k < args.size(); ++k)
            if (Status s = contentsAdd(in, f, owner, entriesOf(args[k])); s != Status::Ok) return s;
        // Wherever it was asked to go, it goes last.
        if (n == "Insert") out = Value::number(numOf(args[0]) == 0 ? 0.0f : static_cast<float>(l->size()));
        return Status::Ok;
    }
    if (n == "Remove" || n == "RemoveAll") {
        Atom* owner = in.contentsOwner(l);
        if (!owner) return in.raise(f, "cannot remove from list");
        const uint32_t had = l->size();
        for (const Value& a : args) contentsRemove(in, owner, entriesOf(a));
        if (n == "RemoveAll") out = Value::number(static_cast<float>(had - l->size()));
        if (n == "Remove") out = Value::number(0);
        return Status::Ok;
    }
    if (n == "Cut" || n == "Splice") {
        ListRange r;
        if (Status s = spliceRange(in, f, l->size(), args, n == "Splice" && args.size() > 2, r); s != Status::Ok)
            return s;
        Atom* owner = in.contentsOwner(l);
        if (!owner) return in.raise(f, "special list may not be cut");
        contentsRemove(in, owner, std::vector<Value>(l->begin() + r.from, l->begin() + r.to));
        for (size_t k = 2; k < args.size() && n == "Splice"; ++k)
            if (Status s = contentsAdd(in, f, owner, entriesOf(args[k])); s != Status::Ok) return s;
        return Status::Ok;
    }
    handled = false;
    return Status::Ok;
}

}  // namespace within::vm
