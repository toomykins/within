// Static appearances: what `X.appearance` reads and what an overlays or underlays list holds. Each is a frozen /image,
// and equal looks are one object, so comparing two of them, or finding one in a list, is comparing references. Tests:
// tests/data/appearance/looks.dme and looklist.dme.
#include <algorithm>

#include "interp.h"
#include "ops.h"

namespace within::vm {

namespace {

constexpr uint32_t kGone = 0xffffffff;  // a slot of the table whose look has gone

uint64_t mix(uint64_t h, uint64_t v) {
    h = (h ^ v) * 0x9e3779b97f4a7c15ull;
    return h ^ (h >> 29);
}

// The parts of a value that make it what it is: a list by its elements, a filter by its parameters, a transform by its
// cells. An identity transform and an empty list read as null.
uint64_t hashOf(Interp& in, const Value& v) {
    if (!v.isHeap() || v.isString()) return v.bits();
    if (v.isList()) {
        const List* l = v.list();
        uint64_t h = 0;
        for (const Value& e : *l) h = mix(h, hashOf(in, e));
        if (h && l->hasAssoc())
            for (const Value& e : *l) h = mix(h, hashOf(in, l->assocGet(e)));
        return l->size() ? h : Value().bits();
    }
    if (in.isFilter(v)) return hashOf(in, v.datum()->peek(0));
    if (isMatrix(in, v)) {
        static constexpr Aff kIdentity{1, 0, 0, 0, 1, 0};
        const Aff a = affOf(in, v);
        if (a == kIdentity) return Value().bits();
        uint64_t h = 1;
        for (float x : a) h = mix(h, Value::number(x).bits());
        return h;
    }
    return v.bits();
}

bool sameLook(Interp& in, const Value& a, const Value& b) {
    if (a.bits() == b.bits()) return true;
    if (hashOf(in, a) != hashOf(in, b)) return false;
    if (a.isList() && b.isList()) {
        const List *x = a.list(), *y = b.list();
        if (x->size() != y->size() || x->hasAssoc() != y->hasAssoc()) return false;
        for (uint32_t i = 0; i < x->size(); ++i)
            if (!sameLook(in, x->at(i), y->at(i)) ||
                (x->hasAssoc() && !sameLook(in, x->assocGet(x->at(i)), y->assocGet(y->at(i)))))
                return false;
        return true;
    }
    if (in.isFilter(a) && in.isFilter(b)) return sameLook(in, a.datum()->peek(0), b.datum()->peek(0));
    if (isMatrix(in, a) && isMatrix(in, b)) return affOf(in, a) == affOf(in, b);
    return hashOf(in, Value()) == hashOf(in, a);  // both read as null
}

}  // namespace

// Where each appearance var of a type sits, and where it goes on an /image.
const Interp::LookMap& Interp::lookMap(const ObjType* src) {
    LookMap& m = lookMaps_[src];
    if (m.slots.empty() || m.count != src->slotCount()) {
        const ObjType* img = prog.types[static_cast<size_t>(prog.typeByPath("/image"))]->ot.get();
        m.count = src->slotCount();
        m.slots.clear();
        for (const DmString* n : lookVarNames(*this))
            if (const uint16_t to = img->slotOf(n); to != ObjType::kNoSlot)
                m.slots.push_back(
                    {src->slotOf(n), to, n, n->view() == "maptext_width" || n->view() == "maptext_height"});
    }
    return m;
}

// The mutable appearances in d's own overlays and underlays become their looks. One that d is itself a part of goes.
void Interp::settleParts(Datum* d) {
    auto live = [](const Value& e) { return e.isHeap() && e.tag() == Tag::Image && !e.datum()->frozen(); };
    settling_.push_back(d);
    for (const DmString* n : {prog.nm.overlays, prog.nm.underlays}) {
        const uint16_t sl = d->type()->slotOf(n);
        const Value lv = sl == ObjType::kNoSlot ? Value() : d->peek(sl);
        if (!lv.isList() || std::none_of(lv.list()->begin(), lv.list()->end(), live)) continue;
        const std::vector<Value> was(lv.list()->begin(), lv.list()->end());
        std::vector<Value> now;
        for (const Value& e : was) {
            if (!live(e))
                now.push_back(e);
            else if (std::find(settling_.begin(), settling_.end(), e.datum()) == settling_.end())
                now.push_back(lookOf(e));
        }
        lv.list()->resize(0);
        for (Value& e : now) lv.list()->append(std::move(e));
    }
    settling_.pop_back();
}

Value Interp::lookOf(const Value& src) {
    const int img = prog.typeByPath("/image");
    if (img < 0) return Value();
    const bool path = src.tag() == Tag::DatumType;
    if (!path && src.datum()->frozen()) return src;
    if (!path && isMutableAppearance(*this, src.datum())) settleParts(src.datum());
    const int st = path ? static_cast<int>(src.immediateId()) : static_cast<int>(src.datum()->vmFlags);
    const TypeInfo& ti = *prog.types[static_cast<size_t>(st)];
    const Datum* d = path ? nullptr : src.datum();
    const LookMap& m = lookMap(ti.ot.get());
    const uint32_t dir = path ? 0 : d->dirState();
    const bool shown = d && !dir && (src.tag() == Tag::Obj || src.tag() == Tag::Mob) &&
                       (d->onScreen() || std::any_of(clients.begin(), clients.end(), [&](const Value& c) {
                            const uint16_t sl = c.datum()->type()->slotOf(prog.nm.screen);
                            const Value l = sl == ObjType::kNoSlot ? Value() : c.datum()->peek(sl);
                            return l.isList() && l.list()->indexOf(src) >= 0;
                        }));
    uint32_t aux = d ? d->vmAux : 0;
    if (!aux) aux = static_cast<uint32_t>(st) + 1;
    if (aux == static_cast<uint32_t>(img) + 1) aux = 0;

    std::array<Value, 64> vals;
    size_t nv = 0;
    Value blank;  // an /image as image() makes it, for a var the source does not have
    uint64_t h = mix(dir | uint32_t(shown), aux);
    for (const LookMap::Var& v : m.slots) {
        Value x;
        if (v.from == ObjType::kNoSlot) {
            if (blank.isNull()) blank = instantiate(img), imageDefaults(*this, blank);
            x = blank.datum()->peek(v.to);
        } else if (d) {
            x = d->peek(v.from);
        } else {
            x = ti.ot->defaultAt(v.from);
        }
        if (ti.visFamily == kVisMutable) {  // it keeps what it was given; its look has the settled form
            if (v.name == prog.nm.color && x.isList() && x.list()->role() != List::kColorMatrix) {
                Value t = instantiate(img);
                imageDefaults(*this, t);
                copyAppearanceSource(*this, t, src);
                return lookOf(t);
            }
            if (v.box && x.isNumber() && x.num() == 0) x = Value::number(32);
            if (v.name == prog.nm.filters && x.isList() && x.list()->size()) {
                Value l = heap.newList();
                for (Value& e : filterCopies(x.list(), nullptr)) l.list()->append(std::move(e));
                x = std::move(l);
            }
        }
        if (path && ti.colorMatrix && v.name == prog.nm.color) {
            x = heap.newList(20);
            for (float c : *ti.colorMatrix) x.list()->append(Value::number(c));
            x.list()->setRole(List::kColorMatrix);
        }
        h = mix(h, hashOf(*this, x));
        vals[nv++] = std::move(x);
    }
    const uint32_t hash = uint32_t(h ^ (h >> 32));

    if ((lookUsed_ + 1) * 2 > lookTable_.size()) growLooks();
    const size_t mask = lookTable_.size() - 1;
    for (size_t i = hash & mask; lookTable_[i]; i = (i + 1) & mask) {
        if (lookTable_[i] == kGone || lookHash_[lookTable_[i] - 1] != hash) continue;
        auto* e = static_cast<Datum*>(heap.byId(Tag::Image, lookTable_[i] - 1));
        if (!e || e->vmAux != aux || e->dirState() != dir || e->onScreen() != shown) continue;
        size_t k = 0;
        while (k < m.slots.size() && sameLook(*this, e->peek(m.slots[k].to), vals[k])) ++k;
        if (k == m.slots.size()) return Value::of(e);
    }

    Value look = instantiate(img);
    Datum* e = look.datum();
    for (size_t k = 0; k < m.slots.size(); ++k) putAppearanceVar(*this, e, m.slots[k].name, vals[k]);
    const uint16_t fs = e->type()->slotOf(prog.nm.filters);
    if (fs != ObjType::kNoSlot && e->peek(fs).isList()) {  // its own filters: the source's may still change
        List* l = e->get(fs).list();
        for (uint32_t i = 0; i < l->size(); ++i) {
            if (!isFilter(l->at(i))) continue;
            l->set(i, copyFilter(l->at(i), nullptr));
        }
    }
    e->vmAux = aux;
    e->setDirState(dir);
    e->setOnScreen(shown);
    e->freeze();
    const uint32_t id = e->id();
    if (lookHash_.size() <= id) lookHash_.resize(id + 1 + id / 2);
    lookHash_[id] = hash;
    placeLook(id + 1);
    ++lookUsed_;
    return look;
}

void Interp::placeLook(uint32_t entry) {
    const size_t mask = lookTable_.size() - 1;
    size_t i = lookHash_[entry - 1] & mask;
    while (lookTable_[i]) i = (i + 1) & mask;
    lookTable_[i] = entry;
}

void Interp::growLooks() {
    std::vector<uint32_t> old = std::move(lookTable_);
    size_t live = 0;
    for (uint32_t e : old) live += e && e != kGone;
    size_t cap = 1024;
    while (cap < live * 4) cap *= 2;
    lookTable_.assign(cap, 0);
    lookUsed_ = live;
    for (uint32_t e : old)
        if (e && e != kGone) placeLook(e);
}

void Interp::lookGone(const Datum* d) {
    const uint32_t id = d->id();
    const size_t mask = lookTable_.size() - 1;
    for (size_t i = lookHash_[id] & mask; lookTable_[i]; i = (i + 1) & mask)
        if (lookTable_[i] == id + 1) {
            lookTable_[i] = kGone;
            return;
        }
}

// The look image(v) has, for a text (an icon state of whatever wears it), a file or an /icon.
Value Interp::lookOfPart(const Value& v) {
    Value obj = instantiate(prog.typeByPath("/image"));
    imageDefaults(*this, obj);
    if (v.isString()) {
        setVisual(*this, obj, "icon_state", v);
        obj.datum()->vmAux = kTextAppearance;
    } else {
        setVisual(*this, obj, "icon", v);
    }
    if (v.isString() || iconIsIcon(*this, v)) setVisual(*this, obj, "mouse_drop_pointer", Value::number(0));
    return lookOf(obj);
}

// What a list of overlays holds for an entry given to it; null for what has no look.
Value Interp::overlayEntry(const List* l, const Value& e) {
    if (e.isNull() || e.isNumber() || e.isList()) return Value();
    if (e.isString() || prog.isResource(e) || isFileValue(e) || iconIsIcon(*this, e)) return lookOfPart(e);
    if (e.tag() == Tag::DatumType) {
        const int t = static_cast<int>(e.immediateId());
        return t < prog.typeCount() && prog.types[static_cast<size_t>(t)]->atomRooted ? lookOf(e) : Value();
    }
    if (!e.isHeap() || !isAppearanceSource(*this, e) || e.datum()->deleted()) return Value();
    return l->liveEntries() && e.tag() == Tag::Image ? e : lookOf(e);
}

// What `L -= probe` takes out of a list of overlays: the last entry with the probe's look.
Value Interp::overlayMatch(const List* l, const Value& probe) {
    const Value look = probe.isHeap() && !probe.isString() && probe.tag() == Tag::Image && !probe.datum()->deleted()
                           ? lookOf(probe)
                           : overlayEntry(l, probe);
    if (look.isNull()) return look;
    for (uint32_t i = l->size(); i-- > 0;) {
        const Value& e = l->at(i);
        if (e.identical(look) || e.identical(probe)) return e;
        if (e.tag() == Tag::Image && !e.datum()->frozen() && !e.datum()->deleted() && lookOf(e).identical(look))
            return e;
    }
    return look;
}

}  // namespace within::vm
