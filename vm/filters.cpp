// filter() values. A filter is an object with one var, the association of its parameters in the order json_encode shows
// them. An atom's `filters` list holds copies of what it is given.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unordered_set>

#include "icon.h"
#include "ops.h"

namespace within::vm {

namespace {

enum Kind : uint8_t { kNum, kWord, kSmallByte, kRgba, kMatrix20, kIconRes, kIconFirst, kTextArg, kPlace };

struct Param {
    const char* name;
    Kind kind;
    double def = 0;  // a kRgba default is 0xrrggbbaa
};
struct Type {
    const char* name;
    std::vector<Param> params;
};

const std::vector<Type>& types() {
    static const std::vector<Type> t = {
        {"alpha", {{"icon", kIconRes}, {"x", kNum}, {"y", kNum}, {"flags", kWord}, {"render_source", kTextArg}}},
        {"angular_blur", {{"x", kNum}, {"y", kNum}, {"size", kNum, 0.01}, {"offset", kNum}}},
        {"bloom", {{"size", kNum}, {"offset", kNum}, {"threshold", kRgba}}},
        {"blur", {{"size", kNum, 1}}},
        {"color", {{"color", kMatrix20}, {"space", kWord}}},
        {"displace",
         {{"icon", kIconFirst},
          {"x", kNum},
          {"y", kNum},
          {"flags", kWord},
          {"size", kNum},
          {"render_source", kTextArg}}},
        {"drop_shadow", {{"x", kNum, 1}, {"y", kNum, -1}, {"color", kRgba, 0x80}, {"size", kNum}, {"offset", kNum}}},
        {"layer",
         {{"icon", kIconRes},
          {"x", kNum},
          {"y", kNum},
          {"transform", kPlace},
          {"color", kMatrix20},
          {"blend_mode", kSmallByte},
          {"flags", kWord},
          {"render_source", kTextArg}}},
        {"motion_blur", {{"x", kNum}, {"y", kNum}}},
        {"outline", {{"color", kRgba, 0xff}, {"flags", kWord}, {"size", kNum, 1}}},
        {"radial_blur", {{"x", kNum}, {"y", kNum}, {"size", kNum, 1}, {"offset", kNum}}},
        {"rays",
         {{"density", kNum, 20},
          {"x", kNum},
          {"y", kNum},
          {"color", kMatrix20},
          {"flags", kWord, 3},
          {"size", kNum, 16},
          {"offset", kNum},
          {"threshold", kNum, 0.5},
          {"factor", kNum}}},
        {"ripple",
         {{"x", kNum},
          {"y", kNum},
          {"repeat", kNum, 2},
          {"falloff", kNum, 1},
          {"flags", kWord},
          {"size", kNum, 1},
          {"radius", kNum}}},
        {"wave", {{"x", kNum}, {"y", kNum}, {"flags", kWord}, {"size", kNum, 1}, {"offset", kNum}}},
    };
    return t;
}

const Type* typeNamed(const Value& v) {
    if (!v.isString()) return nullptr;
    for (const Type& t : types())
        if (v.str()->view() == t.name) return &t;
    return nullptr;
}

const Param* paramNamed(const Type& t, std::string_view name) {
    for (const Param& p : t.params)
        if (name == p.name) return &p;
    return nullptr;
}
const Param* colorOf(const Type& t) {  // what `alpha` belongs to
    for (const Param& p : t.params)
        if (p.kind == kRgba || p.kind == kMatrix20) return &p;
    return nullptr;
}

Value numv(double d) { return Value::number(static_cast<float>(d)); }
double clampWhole(const Value& v, double hi) {
    const double x = v.isNumber() ? double(v.num()) : 0;
    return std::isnan(x) ? 0 : std::max(0.0, std::min(hi, std::trunc(x)));
}

Value rgbaText(Heap& heap, uint32_t c) {
    char b[16];
    if ((c & 255) == 255)
        std::snprintf(b, sizeof b, "#%06x", c >> 8);
    else
        std::snprintf(b, sizeof b, "#%08x", c);
    return heap.str(b);
}
uint32_t packed(const icon::Px& c) {
    return uint32_t(c.r) << 24 | uint32_t(c.g) << 16 | uint32_t(c.b) << 8 | uint32_t(c.a);
}

Value numberList(Heap& heap, const float* m, uint32_t n) {
    Value l = heap.newList(n);
    for (uint32_t k = 0; k < n; ++k) l.list()->append(Value::number(m[k]));
    return l;
}

Value matrixStored(Heap& heap, const Value& v) {
    float m[20] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0};
    icon::Px c;
    bool hasAlpha = false;
    if (v.isString() && icon::parseColor(std::string(v.str()->view()), c, hasAlpha)) {
        m[0] = float(c.r) / 255, m[5] = float(c.g) / 255, m[10] = float(c.b) / 255, m[15] = float(c.a) / 255;
    } else if (v.isList()) {
        float given[20];
        int a = -1;
        if (colorOfList(*v.list(), 255, given, a) != ColorKind::None) std::memcpy(m, given, sizeof m);
    }
    return numberList(heap, m, 20);
}

Value placeStored(Interp& in, const Value& v) {
    float m[6] = {1, 0, 0, 0, 1, 0};
    const Value t = v.isNull() ? v : transformStored(in, v);
    if (t.isHeap() && !t.isString() && !t.isList()) {
        static const char* const kCells[6] = {"a", "b", "c", "d", "e", "f"};
        const Datum* d = t.datum();
        for (int k = 0; k < 6; ++k) {
            const DmString* n = in.heap.strings().find(kCells[k]);
            const uint16_t s = n ? d->type()->slotOf(n) : ObjType::kNoSlot;
            if (s != ObjType::kNoSlot && d->peek(s).isNumber()) m[k] = d->peek(s).num();
        }
    }
    return numberList(in.heap, m, 6);
}

Value defaultOf(Interp& in, const Param& p) {
    switch (p.kind) {
        case kRgba: return rgbaText(in.heap, uint32_t(p.def));
        case kMatrix20: return matrixStored(in.heap, Value());
        case kIconRes: return Value();
        case kIconFirst: {  // the world's first resource, by its number
            const Value first = Value::immediate(Tag(0x0c), 0);
            return in.prog.isResource(first) ? first : Value();
        }
        case kTextArg: return in.heap.str("");
        case kPlace: return placeStored(in, Value());
        default: return numv(p.def);
    }
}

// What the parameter holds after it is given `v`; false for a colour that is none.
bool stored(Interp& in, const Param& p, const Value& v, Value& out) {
    switch (p.kind) {
        case kNum: out = v.isNumber() ? v : numv(0); break;
        case kWord: out = numv(clampWhole(v, 65535)); break;
        case kSmallByte: out = numv(clampWhole(v, 255)); break;
        case kRgba: {
            icon::Px c;
            bool hasAlpha = false;
            if (!v.isString() || !icon::parseColor(std::string(v.str()->view()), c, hasAlpha)) return false;
            out = rgbaText(in.heap, packed(c));
            break;
        }
        case kMatrix20: out = matrixStored(in.heap, v); break;
        case kIconRes:
        case kIconFirst:
            out = iconIsIcon(in, v)       ? iconAsResource(in, v)
                  : in.isFileValue(v)     ? fileAsIcon(in, v)
                  : in.prog.isResource(v) ? v
                                          : Value();
            break;
        case kTextArg: out = v.isString() ? v : in.heap.str(""); break;
        case kPlace: out = placeStored(in, v); break;
    }
    return true;
}

Value keyv(Interp& in, const char* s) { return in.heap.str(s); }

const List* paramsOf(const Datum* flt) {
    const Value& p = flt->peek(0);
    return p.isList() ? p.list() : nullptr;
}
const Type* typeOfFilter(Interp& in, const Datum* flt) {
    const List* p = paramsOf(flt);
    return p ? typeNamed(p->assocGet(keyv(in, "type"))) : nullptr;
}

// Gives one parameter a value. `alpha` is the last part of the type's colour.
bool put(Interp& in, const Type& t, List* params, std::string_view name, const Value& v, std::string& error) {
    if (const Param* p = paramNamed(t, name)) {
        Value to;
        if (!stored(in, *p, v, to)) {
            error = "bad color";
            return false;
        }
        params->assocSet(keyv(in, p->name), std::move(to));
        return true;
    }
    const Param* c = name == "alpha" ? colorOf(t) : nullptr;
    if (!c) {
        error = "filter argument " + std::string(name) + " not found\n";
        return false;
    }
    const Value key = keyv(in, c->name);
    const Value now = params->assocGet(key);
    if (c->kind == kRgba) {
        icon::Px px;
        bool hasAlpha = false;
        if (now.isString()) icon::parseColor(std::string(now.str()->view()), px, hasAlpha);
        px.a = uint8_t(clampWhole(v, 255));
        params->assocSet(key, rgbaText(in.heap, packed(px)));
    } else if (now.isList()) {
        float m[20];
        for (uint32_t k = 0; k < 20; ++k) m[k] = now.list()->at(k).num();
        m[15] = v.isNumber() ? v.num() : 0;
        params->assocSet(key, numberList(in.heap, m, 20));
    }
    return true;
}

bool sameNumbers(const List* a, const List* b) {
    if (a->size() != b->size()) return false;
    for (uint32_t k = 0; k < a->size(); ++k)
        if (!a->at(k).identical(b->at(k))) return false;
    return true;
}

// Whether two filters are of one type with one name and equal parameters.
bool alike(const Datum* a, const Datum* b) {
    const List *p = paramsOf(a), *q = paramsOf(b);
    if (!p || !q || p->size() != q->size()) return false;
    for (const Value& key : *p) {
        if (!q->assocHas(key)) return false;
        const Value x = p->assocGet(key), y = q->assocGet(key);
        if (x.isList() && y.isList() ? !sameNumbers(x.list(), y.list()) : !x.identical(y)) return false;
    }
    return true;
}

}  // namespace

bool Interp::isFilter(const Value& v) const {
    return v.isHeap() && !v.isString() && !v.isList() && v.tag() != Tag::Image &&
           v.datum()->vmFlags == static_cast<uint32_t>(prog.filterType);
}

Value Interp::makeFilter(const List* args, std::string& error) {
    const Type* t = args ? typeNamed(args->assocGet(keyv(*this, "type"))) : nullptr;
    if (!t) return Value();
    Value params = heap.newList(uint32_t(t->params.size()) + 2);
    List* p = params.list();
    auto add = [&](const char* name, Value v) {
        const Value key = keyv(*this, name);
        p->append(key);
        p->assocSet(key, std::move(v));
    };
    add("type", keyv(*this, t->name));
    if (const Value name = args->assocGet(keyv(*this, "name")); name.isString()) add("name", name);
    for (const Param& q : t->params) add(q.name, defaultOf(*this, q));
    for (const Value& k : *args) {
        if (!k.isString() || !args->assocHas(k) || k.str()->view() == "type" || k.str()->view() == "name") continue;
        if (!put(*this, *t, p, k.str()->view(), args->assocGet(k), error)) return Value();
    }
    Value f = instantiate(prog.filterType);
    f.datum()->set(0, std::move(params));
    f.datum()->set(1, numv(0));
    return f;
}

Value Interp::filterName(const Datum* flt) const {
    const List* p = paramsOf(flt);
    const DmString* key = heap.strings().find("name");
    const Value n = p && key ? p->assocGet(Value::of(const_cast<DmString*>(key))) : Value();
    return n.isString() && n.str()->view().empty() ? Value() : n;
}

// A filter hanging in a list has a number there, kept until it is taken out. What DM gets when it reads one from the
// list only stands for it: it is found again by its name, the last that has it, or by the number if it has no name.
Datum* Interp::filterEntry(const Datum* flt) {
    if (!flt->vmAux) return const_cast<Datum*>(flt);
    auto it = filterLists_.find(flt->vmAux - 1);
    HeapObject* o = it == filterLists_.end() ? nullptr : heap.byId(Tag(it->second >> 24), it->second & 0xffffff);
    if (!o) return nullptr;
    const Datum* d = static_cast<Datum*>(o);
    const uint16_t s = d->type()->slotOf(prog.nm.filters);
    if (d->deleted() || s == ObjType::kNoSlot || !d->peek(s).isList()) return nullptr;
    const List* l = d->peek(s).list();
    if (l->id() + 1 != flt->vmAux) return nullptr;
    if (l->indexOf(Value::of(const_cast<Datum*>(flt))) >= 0) return const_cast<Datum*>(flt);
    const Value name = filterName(flt);
    if (name.isString()) {
        const Value e = filterNamed(l, name);
        return e.isNull() ? nullptr : e.datum();
    }
    for (uint32_t k = l->size(); k-- > 0;)
        if (isFilter(l->at(k)) && l->at(k).datum()->peek(1).identical(flt->peek(1))) return l->at(k).datum();
    return nullptr;
}

// What DM gets for `e` of the list: a value of its own that shares the parameters.
Value Interp::filterHandle(const List* l, const Value& e) {
    if (l->role() != List::kFilters || !isFilter(e)) return e;
    Value h = instantiate(prog.filterType);
    h.datum()->set(0, e.datum()->peek(0));
    h.datum()->set(1, e.datum()->peek(1));
    h.datum()->vmAux = l->id() + 1;
    return h;
}

Value Interp::copyFilter(const Value& v, const List* into) {
    const Datum* from = filterEntry(v.datum());
    if (!from) return Value();
    Value c = instantiate(prog.filterType);
    if (const List* p = paramsOf(from)) {
        Value q = heap.newList(p->size());
        for (const Value& key : *p) q.list()->append(key), q.list()->assocSet(key, p->assocGet(key));
        c.datum()->set(0, std::move(q));  // a stored list or colour is replaced, never changed, so it can be shared
    }
    c.datum()->set(1, from->peek(1));
    c.datum()->vmAux = into ? into->id() + 1 : 0;
    return c;
}

// Hangs a copy of `v` in a `filters` list, at the end or in the place of another, with a number no other there has.
void Interp::hangFilter(List* l, const Value& v, int64_t at) {
    Value c = copyFilter(v, l);
    if (c.isNull()) {
        if (at >= 0) l->removeAt(uint32_t(at));
        return;
    }
    float last = 0, own = c.datum()->peek(1).num();
    for (const Value& e : *l)
        if (isFilter(e)) {
            last = std::max(last, e.datum()->peek(1).num());
            if (e.datum()->peek(1).num() == own) own = 0;
        }
    c.datum()->set(1, numv(own ? own : last + 1));
    if (at >= 0)
        l->set(uint32_t(at), std::move(c));
    else
        l->append(std::move(c));
}

// Of several filters with one name the last stays.
void Interp::dropDoubledFilters(std::vector<Value>& items) const {
    for (size_t k = items.size(); k-- > 0;) {
        const Value name = isFilter(items[k]) ? filterName(items[k].datum()) : Value();
        for (size_t j = k + 1; name.isString() && j < items.size(); ++j)
            if (isFilter(items[j]) && filterName(items[j].datum()).identical(name)) {
                items.erase(items.begin() + std::ptrdiff_t(k));
                break;
            }
    }
}
void Interp::dropDoubledFilters(Datum* holder) {
    const uint16_t s = holder->type()->slotOf(prog.nm.filters);
    if (s == ObjType::kNoSlot || !holder->peek(s).isList()) return;
    List* l = holder->peek(s).list();
    std::vector<Value> items(l->begin(), l->end());
    dropDoubledFilters(items);
    if (items.size() == l->size()) return;
    l->resize(0);
    for (Value& e : items) l->append(std::move(e));
}

// What a removal takes: the one of a name, or the first that reads the same as a filter.
Value Interp::filterMatch(const List* l, const Value& v) {
    if (v.isString()) return filterNamed(l, v);
    if (!isFilter(v)) return v;
    if (const Datum* from = filterEntry(v.datum()))
        for (const Value& e : *l)
            if (isFilter(e) && alike(e.datum(), from)) return e;
    return Value();
}

bool Interp::filterHas(const Datum* flt, std::string_view name) {
    flt = filterEntry(flt);
    const Type* t = flt ? typeOfFilter(*this, flt) : nullptr;
    return t && (paramNamed(*t, name) || (name == "alpha" && colorOf(*t)));
}

// The parameters as DM sees them.
Value Interp::filterShown(const Value& v) {
    const Datum* from = filterEntry(v.datum());
    const Value p = (from ? from : v.datum())->peek(0);
    const Value factor = keyv(*this, "factor");
    if (!p.isList() || !p.list()->assocHas(factor)) return p;
    Value c = copyFilter(v, nullptr).datum()->peek(0);
    c.list()->assocSet(factor, p.list()->assocGet(keyv(*this, "threshold")));
    return c;
}

Datum* Interp::filterWearer(const List* l) {
    auto it = filterLists_.find(l->id());
    HeapObject* o = it == filterLists_.end() ? nullptr : heap.byId(Tag(it->second >> 24), it->second & 0xffffff);
    return static_cast<Datum*>(o);
}

// A list of filters reads as "<its wearer>.filters", a filter in it as that and its place, a loose one as nothing.
std::string Interp::filterListText(const List* l) {
    if (l->liveEntries()) return "/list";
    Datum* w = filterWearer(l);
    return (w ? toText(Value::of(w)) : "") + ".filters";
}
std::string Interp::filterText(const Value& v) {
    if (!v.datum()->vmAux) return "";
    auto it = filterLists_.find(v.datum()->vmAux - 1);
    HeapObject* o = it == filterLists_.end() ? nullptr : heap.byId(Tag(it->second >> 24), it->second & 0xffffff);
    const Datum* entry = filterEntry(v.datum());
    const Datum* holder = entry ? filterHolder(entry) : nullptr;
    const int64_t at = holder ? holder->peek(holder->type()->slotOf(prog.nm.filters))
                                        .list()
                                        ->indexOf(Value::of(const_cast<Datum*>(entry))) +
                                    1
                              : 0;
    return (o ? toText(Value::of(static_cast<Datum*>(o))) : "") + ".filters[" + std::to_string(at) + "]";
}

// The filters a thing wears when it is given this list: the arguments of one filter(), or the filters among its entries.
std::vector<Value> Interp::filterCopies(const List* l, const List* into) {
    std::vector<Value> out;
    if (l->hasAssoc()) {
        std::string error;
        if (Value one = makeFilter(l, error); !one.isNull()) out.push_back(copyFilter(one, into));
    }
    if (out.empty())
        for (const Value& e : *l)
            if (isFilter(e))
                if (Value c = copyFilter(e, into); !c.isNull()) out.push_back(std::move(c));
    if (l->role() != List::kFilters) dropDoubledFilters(out);
    if (!into) return out;
    float last = 0;
    for (const Value& e : out) last = std::max(last, e.datum()->peek(1).num());
    std::unordered_set<float> used;
    for (Value& e : out) {
        const float own = e.datum()->peek(1).num();
        if (!own || !used.insert(own).second) e.datum()->set(1, numv(++last));
    }
    return out;
}

// The thing whose `filters` hold this filter; null for one that no longer hangs anywhere, or never did.
Datum* Interp::filterHolder(const Datum* flt) {
    if (!flt->vmAux || !filterEntry(flt)) return nullptr;
    const uint32_t w = filterLists_.find(flt->vmAux - 1)->second;
    return static_cast<Datum*>(heap.byId(Tag(w >> 24), w & 0xffffff));
}

void Interp::noteFilterList(const Datum* d, const List* l) {
    filterLists_[l->id()] = uint32_t(d->tag()) << 24 | d->id();
}

Value Interp::filterNamed(const List* l, const Value& name) const {
    const DmString* key = heap.strings().find("name");
    for (uint32_t k = l->size(); key && k-- > 0;) {
        const Value& e = l->at(k);
        if (!isFilter(e)) continue;
        const List* p = paramsOf(e.datum());
        if (p && p->assocGet(Value::of(const_cast<DmString*>(key))).identical(name)) return e;
    }
    return Value();
}

Status Interp::filterGetVar(Frame& f, const Datum* flt, std::string_view name, Value& out) {
    flt = filterEntry(flt);
    if (!flt) return raise(f, "bad filter");
    const Type* t = typeOfFilter(*this, flt);
    const List* p = paramsOf(flt);
    if (!t || !p) return raise(f, "bad filter");
    if (name == "type" || name == "name") {
        out = p->assocGet(keyv(*this, name == "type" ? "type" : "name"));
        return Status::Ok;
    }
    if (const Param* q = paramNamed(*t, name == "factor" ? "threshold" : name)) {
        out = p->assocGet(keyv(*this, q->name));
        if (q->kind == kPlace && out.isList()) {
            Value m = transformCopy(Value());
            static const char* const kCells[6] = {"a", "b", "c", "d", "e", "f"};
            for (uint32_t k = 0; m.isHeap() && k < 6; ++k)
                if (const DmString* n = heap.strings().find(kCells[k]))
                    if (const uint16_t s = m.datum()->type()->slotOf(n); s != ObjType::kNoSlot)
                        m.datum()->set(s, out.list()->at(k));
            out = std::move(m);
        } else if (out.isList()) {
            float m[20];
            for (uint32_t k = 0; k < 20; ++k) m[k] = out.list()->at(k).num();
            out = numberList(heap, m, 20);
        }
        return Status::Ok;
    }
    if (const Param* c = name == "alpha" ? colorOf(*t) : nullptr) {
        const Value now = p->assocGet(keyv(*this, c->name));
        icon::Px px;
        bool hasAlpha = false;
        if (now.isList())
            out = now.list()->at(15);
        else if (now.isString() && icon::parseColor(std::string(now.str()->view()), px, hasAlpha))
            out = numv(px.a);
        return Status::Ok;
    }
    return raise(f, "filter argument %s not found\n", std::string(name).c_str());
}

Status Interp::filterSetVar(Frame& f, Datum* flt, std::string_view name, const Value& v) {
    Datum* holder = filterHolder(flt);
    flt = filterEntry(flt);
    if (!flt) return raise(f, "bad filter");
    const Type* t = typeOfFilter(*this, flt);
    if (!t) return raise(f, "bad filter");
    if (Status s = checkFiles(f, v); s != Status::Ok) return s;
    std::string error;
    if (!put(*this, *t, flt->get(0).list(), name, v, error)) return raise(f, "%s", error.c_str());
    if (holder) holder->noteChanged();
    return Status::Ok;
}

}  // namespace within::vm
