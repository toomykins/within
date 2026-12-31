// Lists: construction, indexing, membership, member procs, operators and for-in.
#include <algorithm>
#include <cmath>

#include "opcodes.h"
#include "ops.h"

namespace within::vm {

namespace {

int64_t truncInt(const Value& v) {
    if (!v.isNumber()) return 0;
    float x = v.num();
    if (std::isnan(x) || std::isinf(x)) return 0;
    return static_cast<int64_t>(x);
}

Value copyList(Interp& in, const List* l, int64_t start, int64_t end) {
    int64_t n = l->size();
    const bool alist = l->role() == List::kAlist;
    if (start < 1) start = 1;
    if (end <= 0 || end > n + 1) end = n + 1;
    Value out = makeList(in);
    for (int64_t k = start; k < end && k <= n; ++k) {
        const Value& e = l->at(static_cast<uint32_t>(k - 1));
        out.list()->append(e);
        if (l->hasAssoc() && l->assocHas(e)) out.list()->assocSet(e, l->assocGet(e));
        if (l->role() == List::kVars) out.list()->assocSet(e, in.varsEntry(l, e));
    }
    if (alist) out.list()->setRole(List::kAlist);
    return out;
}

// `L += x`: a list argument adds every element (with its association), anything else adds one.
void appendOperator(Interp& in, List* l, const Value& rhs) {
    if (l->role() == List::kAlist) {  // a key it has keeps its value, unless a plain list gives another
        const Value keep = rhs;
        const List* r = rhs.isList() ? rhs.list() : nullptr;
        const std::vector<Value> keys = r ? std::vector<Value>(r->begin(), r->end()) : std::vector<Value>{rhs};
        for (const Value& k : keys) {
            const bool given = r && r->role() != List::kAlist && r->assocHas(k);
            if (given || l->indexOf(k) < 0) alistSet(l, k, r ? r->assocGet(k) : Value());
        }
        return;
    }
    auto put = [&](const Value& e) {
        if (l->role() == List::kUnique && (l->indexOf(e) >= 0 || !in.visTakes(l, e))) return;
        if (l->role() == List::kGroup && (e.tag() != Tag::Mob || l->indexOf(e) >= 0)) return;
        if (l->role() == List::kOverlays)
            l->append(in.overlayEntry(l, e));
        else if (l->role() == List::kFilters) {
            if (in.isFilter(e)) in.hangFilter(l, e);
        } else
            l->append(e);
    };
    if (rhs.isList()) {
        const List* r = rhs.list();
        std::vector<Value> snap(r->begin(), r->end());  // rhs may be l itself
        for (const Value& e : snap) {
            put(e);
            if (r->hasAssoc() && r->assocHas(e) && l->role() != List::kOverlays && l->role() != List::kFilters)
                l->assocSet(e, r->assocGet(e));
        }
        return;
    }
    put(rhs);
}

void removeOperator(Interp& in, List* l, const Value& rhs) {
    const bool byAppearance = l->role() == List::kOverlays;
    auto take = [&](const Value& e) {
        l->removeLast(byAppearance ? in.overlayMatch(l, e) : l->role() == List::kFilters ? in.filterMatch(l, e) : e);
    };
    if (rhs.isList()) {
        std::vector<Value> snap(rhs.list()->begin(), rhs.list()->end());
        for (const Value& e : snap) take(e);
        return;
    }
    take(rhs);
}

}  // namespace

Status listIndex(Interp& in, Frame& f, List* l, const Value& idx, int64_t& pos, bool) {
    if (!idx.isNumber() || l->role() == List::kAlist) {
        pos = -1;  // an associative key
        return Status::Ok;
    }
    float x = idx.num();
    int64_t p = (std::isnan(x) || std::isinf(x)) ? 0 : static_cast<int64_t>(x);
    if (p < 1 || p > static_cast<int64_t>(l->size())) return in.raise(f, "list index out of bounds");
    pos = p - 1;
    return Status::Ok;
}

// An alist keeps its keys ordered by kind, then by value: numbers ascending, strings and objects by id.
static bool alistBefore(const Value& a, const Value& b) {
    uint8_t ta = static_cast<uint8_t>(a.tag()), tb = static_cast<uint8_t>(b.tag());
    if (ta != tb) return ta < tb;
    if (a.isNumber()) return a.num() < b.num();
    uint32_t ia = a.isHeap() ? a.ptr()->id() : a.immediateId(), ib = b.isHeap() ? b.ptr()->id() : b.immediateId();
    return ia < ib;
}

// L[key] = v on an alist: a new key goes in at its ordered place.
void alistSet(List* l, const Value& key, Value val) {
    bool known = l->hasAssoc() ? l->assocHas(key) || l->indexOf(key) >= 0 : l->indexOf(key) >= 0;
    l->assocSet(key, std::move(val));
    if (known) return;
    uint32_t at = l->size() - 1;
    while (at > 0 && alistBefore(key, l->at(at - 1))) {
        l->swap(at, at - 1);
        --at;
    }
}

namespace {

bool sameKey(const Value& a, const Value& b) {
    if (a.isNumber() && b.isNumber()) return a.num() == b.num();
    return a.bits() == b.bits();
}

int64_t countOf(const std::vector<Value>& v, const Value& e) {
    int64_t n = 0;
    for (const Value& x : v) n += sameKey(x, e);
    return n;
}

// An element with the association its list gave it, so a rebuild keeps the pairs together.
struct Pair {
    Value key, val;
    bool has = false;
};

Pair pairOf(const List* from, const Value& e) {
    Pair p{e, Value(), false};
    if (from && from->hasAssoc() && from->assocHas(e)) {
        p.has = true;
        p.val = from->assocGet(e);
    }
    return p;
}

void appendPair(List* l, const Pair& p) {
    l->append(p.key);
    if (p.has) l->assocSet(p.key, p.val);
}

// L |= R : multiset union by maximum count. An element taken from R brings R's association.
void combineOperator(Interp& in, List* l, const Value& rhs) {
    if (l->role() == List::kOverlays || l->role() == List::kFilters || l->role() == List::kGroup)
        return appendOperator(in, l, rhs);
    const bool vis = l->role() == List::kUnique;
    if (!rhs.isList()) {
        if (l->indexOf(rhs) < 0 && !(vis && !in.visTakes(l, rhs))) l->append(rhs);
        return;
    }
    const List* rl = rhs.list();
    std::vector<Value> r(rl->begin(), rl->end());
    std::vector<Pair> add;
    for (const Value& e : r) {
        int64_t have = 0;
        for (const Value& x : *l) have += sameKey(x, e);
        have += int64_t(std::count_if(add.begin(), add.end(), [&](const Pair& p) { return sameKey(p.key, e); }));
        if (have < (vis ? 1 : countOf(r, e))) add.push_back(pairOf(rl, e));
    }
    for (const Pair& p : add) {
        if (vis && !in.visTakes(l, p.key)) continue;
        bool had = l->assocHas(p.key);
        l->append(p.key);
        if (p.has && !had) l->assocSet(p.key, p.val);
    }
}

// L &= R : multiset intersection by minimum count, in L's order. A survivor keeps L's association.
void maskOperator(List* l, const Value& rhs) {
    std::vector<Value> r;
    if (rhs.isList())
        r.assign(rhs.list()->begin(), rhs.list()->end());
    else
        r.push_back(rhs);
    std::vector<Pair> keep;
    for (const Value& e : *l) {
        for (size_t k = 0; k < r.size(); ++k)
            if (sameKey(r[k], e)) {
                keep.push_back(pairOf(l, e));
                r.erase(r.begin() + static_cast<long>(k));
                break;
            }
    }
    l->resize(0);
    for (const Pair& p : keep) appendPair(l, p);
}

// L ^= R : multiset symmetric difference, L's survivors first, then R's; each keeps its own list's association.
void symDiffOperator(List* l, const Value& rhs) {
    const List* rl = rhs.isList() ? rhs.list() : nullptr;
    std::vector<Value> r, lv(l->begin(), l->end());
    if (rl)
        r.assign(rl->begin(), rl->end());
    else
        r.push_back(rhs);
    std::vector<Pair> keepL;
    std::vector<Value> keepR = r;
    for (const Value& e : lv) {
        bool matched = false;
        for (size_t k = 0; k < keepR.size(); ++k)
            if (sameKey(keepR[k], e)) {
                keepR.erase(keepR.begin() + static_cast<long>(k));
                matched = true;
                break;
            }
        if (!matched) keepL.push_back(pairOf(l, e));
    }
    std::vector<Pair> tail;
    for (const Value& e : keepR) tail.push_back(pairOf(rl, e));
    l->resize(0);
    for (const Pair& p : keepL) appendPair(l, p);
    for (const Pair& p : tail) appendPair(l, p);
}

}  // namespace

Status listBinary(Interp& in, Frame&, uint16_t op, const Value& l, const Value& rhs, Value& out) {
    out = copyList(in, l.list(), 1, 0);
    switch (op) {
        case OP_ADD: appendOperator(in, out.list(), rhs); break;
        case OP_SUB: removeOperator(in, out.list(), rhs); break;
        case OP_BOR: combineOperator(in, out.list(), rhs); break;
        case OP_BAND: maskOperator(out.list(), rhs); break;
        default: symDiffOperator(out.list(), rhs); break;
    }
    return Status::Ok;
}

Status listCompound(Interp& in, Frame& f, uint16_t op, const Value& cur, const Value& rhs) {
    List* l = cur.list();
    if (l->contentsView()) return contentsCompound(in, f, op, cur, rhs);
    if (l->role() == List::kVerbs && (op == OP_ADDA || op == 0x4b)) return verbsAdd(in, f, l, rhs);
    if (l->fixedView() && !(rhs.isList() && rhs.list()->size() == 0))
        return in.raise(f, "%s",
                        op == OP_ADDA || op == 0x4b ? "cannot append to list"
                        : op == 0x46                ? "cannot remove from list"
                                                    : "special list may not be cut");
    switch (op) {
        case OP_ADDA:
            if (l->role() == List::kOverlays)
                if (Status s = in.checkFiles(f, rhs); s != Status::Ok) return s;
            appendOperator(in, l, rhs);
            return Status::Ok;
        case 0x46: removeOperator(in, l, rhs); return Status::Ok;
        case 0x4b: combineOperator(in, l, rhs); return Status::Ok;
        case 0x4a: maskOperator(l, rhs); return Status::Ok;
        case 0x4c: symDiffOperator(l, rhs); return Status::Ok;
        default: break;
    }
    return in.defect(f, "list compound assign %#04x is not implemented", unsigned(op));
}

namespace {

Status opLGet(Interp& in, Frame& f, const Ins&) {
    Value idx = f.pop();
    Value lv = f.pop();
    if (lv.isString()) {
        if (!idx.isNumber()) return in.raise(f, "bad index");
        int64_t p = truncInt(idx);
        std::string_view s = lv.str()->view();
        if (p < 1 || p > static_cast<int64_t>(s.size())) return in.raise(f, "list index out of bounds");
        // the whole UTF-8 sequence that starts at that byte
        size_t b = static_cast<size_t>(p - 1);
        size_t n = 1;
        unsigned char c = static_cast<unsigned char>(s[b]);
        if (c >= 0xf0)
            n = 4;
        else if (c >= 0xe0)
            n = 3;
        else if (c >= 0xc0)
            n = 2;
        f.push(in.str(s.substr(b, std::min(n, s.size() - b))));
        return Status::Ok;
    }
    if (!lv.isList()) {
        if (in.pointed(lv)) {
            Value out;
            if (Status s = in.elemLoad(f, lv, idx, out); s != Status::Ok) return s;
            f.push(std::move(out));
            return Status::Ok;
        }
        if (lv.isHeap() && in.typeOf(lv) == in.prog.saveType) {  // F[key] read as a value: the entry, or null
            Value nth;
            if (!saveIndex(in, lv, idx, nth) && !idx.isNull())
                if (Status st = saveRead(in, f, lv, in.toText(idx), nth); st != Status::Ok) return st;
            f.push(std::move(nth));
            return Status::Ok;
        }
        if (ProcInfo* p = in.userOperator(lv, "operator[]")) {  // a datum indexes through its own operator[]
            f.push(in.callFromNative(p, lv, {idx}));
            return Status::Ok;
        }
        if (Value c; isVector(in, lv) && idx.isNumber()) {
            if (!vectorAt(in, lv, truncInt(idx), c)) return in.raise(f, "list index out of bounds");
            f.push(std::move(c));
            return Status::Ok;
        }
        return in.raise(f, "%s", idx.isNumber() ? "cannot read from list" : "bad index");
    }
    List* l = lv.list();
    if (l->role() == List::kVars && !idx.isNumber()) {  // reads the var itself
        Value owner = l->viewOwner(), now;
        if (!idx.isString() || (owner.isHeap() && owner.datum()->deleted())) return in.raise(f, "bad index");
        Status s = in.getField(f, owner, idx.str(), now);
        if (s == Status::Ok) f.push(std::move(now));
        return s;
    }
    if (l->role() == List::kAlist) {
        f.push(l->assocGet(idx));
        return Status::Ok;
    }
    if (l->role() == List::kFilters && idx.isString()) {  // a filter is found by its name
        f.push(in.filterHandle(l, in.filterNamed(l, idx)));
        return Status::Ok;
    }
    if (idx.isNumber()) {
        int64_t p = truncInt(idx);
        if (p < 1 || p > static_cast<int64_t>(l->size())) return in.raise(f, "list index out of bounds");
        const Value& e = l->at(static_cast<uint32_t>(p - 1));
        f.push(l->role() == List::kFilters ? in.filterHandle(l, e) : e);
    } else if (l->contentsView()) {
        return in.raise(f, "bad index");
    } else {
        f.push(l->assocGet(idx));
    }
    return Status::Ok;
}

Status opLSet(Interp& in, Frame& f, const Ins&) {
    Value idx = f.popStale();  // the index slot keeps its reference
    Value lv = f.pop();
    Value val = f.pop();
    if (!lv.isList()) {
        if (in.pointed(lv)) return in.elemStore(f, lv, idx, std::move(val));
        if (ProcInfo* p = in.userOperator(lv, "operator[]=")) {
            in.callFromNative(p, lv, {idx, val});
            return Status::Ok;
        }
        if (isVector(in, lv) && idx.isNumber()) return vectorPut(in, f, lv, truncInt(idx), val);
        return in.raise(f, "%s", idx.isNumber() ? "cannot write to indexed value in this type of list" : "bad index");
    }
    List* l = lv.list();
    if (l->role() == List::kVars) return in.setVarsEntry(f, l, idx, std::move(val));
    if (l->role() == List::kAlist) {
        alistSet(l, idx, std::move(val));
        return Status::Ok;
    }
    if (l->role() == List::kOverlays || l->role() == List::kVerbs || l->role() == List::kUnique || l->contentsView()) {
        if (!idx.isNumber() && (l->role() == List::kUnique || l->contentsView())) return in.raise(f, "bad index");
        return in.raise(f, "cannot write to indexed value in this type of list");
    }
    if (l->role() == List::kFilters) {  // in the place of the one there; anything but a filter only takes it out
        int64_t p = idx.isNumber() ? truncInt(idx) : l->indexOf(in.filterNamed(l, idx)) + 1;
        if (idx.isNumber() && (p < 1 || p > static_cast<int64_t>(l->size())))
            return in.raise(f, "list index out of bounds");
        if (p < 1) return Status::Ok;
        if (in.isFilter(val))
            in.hangFilter(l, val, p - 1);
        else
            l->removeAt(static_cast<uint32_t>(p - 1));
        return Status::Ok;
    }
    if (idx.isNumber()) {
        int64_t p = truncInt(idx);
        if (p < 1 || p > static_cast<int64_t>(l->size())) return in.raise(f, "list index out of bounds");
        listPut(in, l, static_cast<uint32_t>(p - 1), std::move(val));
    } else {
        l->assocSet(idx, std::move(val));
    }
    return Status::Ok;
}

Status opNewList(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    Value l = makeList(in);
    l.list()->reserve(n);
    std::vector<Value> tmp(n);
    for (uint32_t k = n; k-- > 0;) tmp[k] = f.pop();
    for (auto& v : tmp) l.list()->append(std::move(v));
    f.push(std::move(l));
    return Status::Ok;
}

Status opNewListSized(Interp& in, Frame& f, const Ins&) {
    Value n = f.pop();
    Value l = makeList(in);
    double d = n.isNumber() ? n.num() : 0;
    if (d >= kMaxListLen) {
        in.outOfMemory();
        f.push(Value());
        return Status::Ok;
    }
    if (d > 0) l.list()->resize(static_cast<uint32_t>(d));
    f.push(std::move(l));
    return Status::Ok;
}

// list(k = v, ...): a numeric key is an index assignment that records no association.
// alist(k = v, ...): every key is a key, numbers included.
Status opNewAlist(Interp& in, Frame& f, const Ins& i) {
    uint32_t pairs = std::min(i.a, f.sp / 2);
    std::vector<Value> vals(pairs * 2);
    for (uint32_t k = pairs * 2; k-- > 0;) vals[k] = f.pop();
    Value lv = makeList(in);
    lv.list()->setRole(List::kAlist);
    for (uint32_t k = 0; k < pairs; ++k) alistSet(lv.list(), vals[2 * k], std::move(vals[2 * k + 1]));
    f.push(std::move(lv));
    return Status::Ok;
}

Status opNewListAssoc(Interp& in, Frame& f, const Ins& i) {
    uint32_t pairs = std::min(i.a, f.sp / 2);
    std::vector<Value> vals(pairs * 2);
    for (uint32_t k = pairs * 2; k-- > 0;) vals[k] = f.pop();
    Value lv = makeList(in);
    List* l = lv.list();
    for (uint32_t k = 0; k < pairs; ++k) {
        const Value& key = vals[2 * k];
        Value& val = vals[2 * k + 1];
        if (key.isNumber()) {
            int64_t p = truncInt(key);
            if (p < 1) return in.raise(f, "list index out of bounds");
            if (p >= int64_t(kMaxListLen)) return in.raise(f, "list index out of bounds");
            if (static_cast<uint32_t>(p) > l->size()) l->resize(static_cast<uint32_t>(p));
            l->set(static_cast<uint32_t>(p - 1), val);
        } else {
            l->assocSet(key, val);
        }
    }
    f.push(std::move(lv));
    return Status::Ok;
}

Status opIn(Interp& in, Frame& f, const Ins& i) {
    uint32_t sel = i.a;
    if (sel == 0xb || sel == 0xc) {  // x in low to high [step s]
        Value x = f.pop();
        float step = 1;
        if (sel == 0xc) step = numOf(f.pop());
        Value hi = f.pop();
        Value lo = f.pop();
        float xv = numOf(x);
        f.condFlag = step == 1 && numOf(lo) <= xv && xv <= numOf(hi);
        return Status::Ok;
    }
    if (sel != 5) return in.defect(f, "INOP selector %#x is not implemented", sel);
    Value needle = f.pop();
    Value container = f.pop();
    if (container.isList() && !(container.list()->role() == List::kAreaContents && in.reachesOver(in.atomOf(needle)))) {
        f.condFlag = container.list()->indexOf(needle) >= 0;
    } else if (container.isList()) {  // of what reaches over, only what stands in the area
        const Atom* t = in.atomOf(needle)->loc;
        f.condFlag = t && t->loc && t->loc == in.atomOf(container.list()->viewOwner());
    } else if (Atom* a = in.atomOf(container)) {  // an atom's contents; an area's are its turfs and what is on them
        Atom* n = in.atomOf(needle);
        if (a->tag() == Tag::Area) {
            Atom* t = n && n->tag() != Tag::Turf ? n->loc : n;
            f.condFlag = n && t && t->tag() == Tag::Turf && t->loc == a;
        } else {
            const List* c = n && n->loc != a && in.reachesOver(n) ? in.contentsOf(a, false) : nullptr;
            f.condFlag = n && (n->loc == a || (c && c->indexOf(needle) >= 0));
        }
    } else {
        f.condFlag = false;
    }
    return Status::Ok;
}

// The loop variable's type filter is a coarse class mask: mob 1, obj 2, text 4, number 8, file 0x10, turf 0x20, area
// 0x100, message (text) 0x800.
bool classMatches(Interp& in, const Value& v, uint32_t flag) {
    if (v.isString()) return flag & 0x804;
    if (v.isNumber()) return flag & 8;
    if ((flag & 0x10) && (in.prog.resourceOf(v) || in.isFileValue(v))) return true;
    Atom* a = in.atomOf(v);
    if (!a) return false;
    uint32_t bit = 0;
    switch (in.atomKindOf(a)) {
        case 1: bit = 0x20; break;
        case 2: bit = 0x100; break;
        case 3: bit = 0x2; break;
        case 4: bit = 0x1; break;
    }
    return (flag & bit) != 0;
}

Status opSetMode(Interp& in, Frame& f, const Ins& i) {
    uint32_t mode = i.a;
    uint32_t flag = i.b;
    if (flag & 0x1000) flag = 0;  // `as anything`: every element is visited, whatever the variable's type
    Value coll, type;
    if (flag & 0x4000) type = f.pop();  // for(var/client/C), for(var/datum/D): the type, over all there are
    switch (mode) {
        case 5:
        case 0x14: coll = f.pop(); break;
        case 6:
        case 0x13: {
            int n = mode == 0x13 ? 6 : 2;
            Value v[6];
            for (int k = n - 1; k >= 0; --k) v[k] = f.pop();
            coll = blockList(in, v, n);
            break;
        }
        case 7:
        case 8:
        case 0xd:
        case 0xe:
        case 0xf:
        case 0x10:
        case 0x11:
        case 0x12: {
            Value b = f.pop(), a = f.pop();
            static const int kind[] = {0, 0, 0, 0, 0, 0, 0, 0, 1 /*8*/, 0, 0, 0, 0, 2 /*d*/, 3 /*e*/, 4 /*f*/, 5, 6, 7};
            const bool typed = flag && !(flag & 0x100);
            if (flag & 0x4000) flag = 0;
            Enum e;
            e.flag = flag;
            if (Status s = viewLoop(in, f, kind[mode], a, b, flag, typed, e.items); s != Status::Ok) return s;
            if (!f.enums) f.enums = new std::vector<Enum>();
            f.enums->push_back(std::move(e));
            return Status::Ok;
        }
        default: return in.defect(f, "SET-MODE sub-mode %#x is not implemented", mode);
    }
    if (!f.enums) f.enums = new std::vector<Enum>();
    Enum e;
    if (flag & 0x4000) {
        flag = 0;
        if (coll.tag() == Tag::World) {
            e.liveWorld = true;
            e.assoc = std::move(type);
            f.enums->push_back(std::move(e));
            return Status::Ok;
        }
    }
    if (coll.tag() == Tag::World) {
        e.liveWorld = true;
        e.flag = flag;
        f.enums->push_back(std::move(e));
        return Status::Ok;
    }
    if (coll.isList()) {
        e.items.assign(coll.list()->begin(), coll.list()->end());
        if (coll.list()->role() == List::kFilters)
            for (Value& v : e.items) v = in.filterHandle(coll.list(), v);
        if (mode == 0x14) e.assoc = coll;
    } else if (Atom* a = in.atomOf(coll)) {
        // for(x in <atom>) walks its contents, never the atom itself and never nested contents.
        Value view = in.contentsView(a);
        e.items.assign(view.list()->begin(), view.list()->end());
    }
    if (in.anyOverhang())
        if (Atom* a = in.atomOf(coll.isList() && coll.list()->role() == List::kAreaContents ? coll.list()->viewOwner()
                                                                                            : coll);
            a && a->tag() == Tag::Area) {  // what reaches over several of its turfs is visited once, at the first
            std::vector<Value> each, turfs;
            for (const Value& v : e.items)
                if (v.tag() == Tag::Turf) turfs.push_back(v);
            std::vector<uint64_t> seen;
            for (const Value& t : turfs) {
                each.push_back(t);
                if (List* c = in.contentsOf(in.atomOf(t), false))
                    for (const Value& v : *c) {
                        if (in.reachesOver(in.atomOf(v))) {
                            if (std::find(seen.begin(), seen.end(), v.bits()) != seen.end()) continue;
                            seen.push_back(v.bits());
                        }
                        each.push_back(v);
                    }
            }
            e.items = std::move(each);
        }
    if (flag) {
        e.flag = flag;
        std::vector<Value> kept;
        for (Value& v : e.items)
            if (classMatches(in, v, flag)) kept.push_back(std::move(v));
        e.items = std::move(kept);
    }
    f.enums->push_back(std::move(e));
    return Status::Ok;
}

// The next live atom of `for(x in world)`, in the order of world.contents; false at the end.
bool nextWorldAtom(Interp& in, Enum& e, Value& out) {
    static constexpr Tag kTables[3] = {Tag::Mob, Tag::Obj, Tag::Area};
    for (;;) {
        Atom* a = nullptr;
        if (e.stage < 3) {
            IdTable& tab = in.heap.table(kTables[e.stage]);
            if (e.cursor >= tab.bound()) {
                ++e.stage;
                e.cursor = 0;
                continue;
            }
            a = static_cast<Atom*>(tab.get(e.cursor++));
        } else {
            if (e.cursor >= in.gridSize()) return false;
            a = in.gridAt(e.cursor++);
        }
        if (!a || a->deleted()) continue;
        Value v = Value::of(a);
        if (e.flag && !classMatches(in, v, e.flag)) continue;
        out = std::move(v);
        return true;
    }
}

// The next live client or plain datum of the loop's type, in id order; false at the end.
bool nextOfType(Interp& in, Enum& e, Value& out) {
    if (e.assoc.tag() != Tag::DatumType) return false;
    const bool clients = int(e.assoc.immediateId()) == in.prog.typeByPath("/client");
    const Tag tag = clients ? Tag::Client : in.prog.types[e.assoc.immediateId()]->tag;
    if (!clients && tag != Tag::Datum) return false;
    IdTable& tab = in.heap.table(tag);
    while (e.cursor < tab.bound()) {
        auto* d = static_cast<Datum*>(tab.get(e.cursor++));
        if (!d || d->deleted()) continue;
        if (d->vmAux && int(d->vmFlags) == in.prog.matrixType) continue;  // a type's transform, which is no object
        if (!in.prog.isA(int(d->vmFlags), int(e.assoc.immediateId()))) continue;
        out = Value::of(d);
        return true;
    }
    return false;
}

// Removing an entry leaves the snapshot intact, but del() clears references even in saved pairs.
bool deletedEntry(const Value& v) { return v.isHeap() && !v.isString() && !v.isList() && v.datum()->deleted(); }

Status opModeDispatch(Interp& in, Frame& f, const Ins&) {
    if (!f.enums || f.enums->empty()) return in.defect(f, "MODE-dispatch with no active enumerator");
    Enum& e = f.enums->back();
    if (e.liveWorld) {
        Value v;
        if (e.assoc.isNull() ? nextWorldAtom(in, e, v) : nextOfType(in, e, v)) {
            f.push(std::move(v));
            f.condFlag = true;
        } else {
            f.push(Value());
            f.condFlag = false;
            f.enums->pop_back();
        }
        return Status::Ok;
    }
    while (e.pos < e.items.size()) {
        const Value& v = e.items[e.pos++];
        if (deletedEntry(v)) {
            if (e.flag) continue;  // null does not match a class mask
            f.push(Value());
        } else {
            f.push(v);
        }
        f.condFlag = true;
        return Status::Ok;
    }
    f.push(Value());
    f.condFlag = false;
    f.enums->pop_back();
    return Status::Ok;
}

Status opEnumPush(Interp&, Frame& f, const Ins&) {
    if (!f.enumSaves) f.enumSaves = new std::vector<uint32_t>();
    f.enumSaves->push_back(f.enums ? static_cast<uint32_t>(f.enums->size()) : 0);
    return Status::Ok;
}

Status opEnumPop(Interp& in, Frame& f, const Ins&) {
    if (!f.enumSaves || f.enumSaves->empty()) return in.defect(f, "enum-scope POP with no matching PUSH");
    uint32_t d = f.enumSaves->back();
    f.enumSaves->pop_back();
    if (f.enums && d < f.enums->size()) f.enums->resize(d);
    return Status::Ok;
}

Status opAssocFetch(Interp& in, Frame& f, const Ins& i) {
    Value val;
    if (f.enums && !f.enums->empty() && f.enums->back().assoc.isList()) {
        Enum& e = f.enums->back();
        if (!e.valued) {  // the loop walks the pairs the list held when it began
            e.valued = true;
            const List* l = e.assoc.list();
            if (l->role() == List::kVars || l->hasAssoc()) {
                e.vals.reserve(e.items.size());
                for (const Value& k : e.items)
                    e.vals.push_back(l->role() == List::kVars ? in.varsEntry(l, k) : l->assocGet(k));
            }
        }
        if (e.pos && e.pos <= e.vals.size() && !deletedEntry(e.vals[e.pos - 1])) val = e.vals[e.pos - 1];
    }
    return in.storeRef(f, *f.code, static_cast<int32_t>(i.a), std::move(val));
}

Status opIsList(Interp&, Frame& f, const Ins&) {
    Value v = f.pop();
    bool r = v.isList();
    f.condFlag = r;
    f.push(boolv(r));
    return Status::Ok;
}

}  // namespace

Status spliceRange(Interp& in, Frame& f, int64_t len, const std::vector<Value>& args, bool loose, ListRange& out) {
    int64_t start = args.size() > 0 ? truncInt(args[0]) : 1;
    int64_t end = args.size() > 1 ? truncInt(args[1]) : 0;
    if (loose) {
        auto place = [&](int64_t p) { return std::clamp<int64_t>(p <= 0 ? len + 1 + p : p, 1, len + 1); };
        start = args[0].isNumber() ? place(start) : 1;
        end = place(end);
        if (end < start) std::swap(start, end);
    } else {
        if (start < 0 || end < 0 || start > len + 1 || end > len + 1) return in.raise(f, "list index out of bounds");
        if (start < 1) start = 1;
        if (end < 1) end = len + 1;
        if (end < start) end = start;
    }
    out.from = static_cast<uint32_t>(start - 1);
    out.to = static_cast<uint32_t>(end - 1);
    return Status::Ok;
}

Status listMethod(Interp& in, Frame& f, const DmString* name, const Value& lv, std::vector<Value>& args, Value& out,
                  bool& handled) {
    handled = true;
    List* l = lv.list();
    std::string_view n = name->view();
    int64_t len = l->size();
    if (l->fixedView()) {
        const char* no = n == "Add" || n == "Insert"         ? "cannot append to list"
                         : n == "Remove" || n == "RemoveAll" ? "cannot remove from list"
                         : n == "Swap"                       ? "swap not allowed for this list"
                         : n == "Cut"                        ? "special list may not be cut"
                         : n == "Splice"
                             ? (args.size() > 2 ? "special list may not be spliced" : "special list may not be cut")
                             : nullptr;
        if (no) return in.raise(f, "%s", no);
    }
    if (l->contentsView()) {
        Status s = contentsMethod(in, f, n, lv, args, out, handled);
        if (s != Status::Ok || handled) return s;
        handled = true;
    }
    if (l->role() == List::kVerbs && (n == "Insert" || (n == "Splice" && args.size() > 2))) {  // it keeps its order
        ListRange r;
        if (n == "Splice")
            if (Status s = spliceRange(in, f, len, args, true, r); s != Status::Ok) return s;
        l->cut(r.from, r.to);
        for (size_t k = n == "Insert" ? 1 : 2; k < args.size(); ++k)
            if (Status s = verbsAdd(in, f, l, args[k]); s != Status::Ok) return s;
        out = n == "Insert" ? Value::number(static_cast<float>(l->size())) : Value();
        return Status::Ok;
    }
    if (n == "Add") {
        for (const Value& v : args) {
            if (l->role() == List::kVerbs) {
                if (Status s = verbsAdd(in, f, l, v); s != Status::Ok) return s;
                continue;
            }
            if (l->role() == List::kOverlays)
                if (Status s = in.checkFiles(f, v); s != Status::Ok) return s;
            appendOperator(in, l, v);
        }
        out = Value();
        return Status::Ok;
    }
    // An overlays list holds appearances: a probe takes out whatever reads the same, and Remove reports 0 whether or
    // not it removed anything.
    const bool byAppearance = l->role() == List::kOverlays;
    if (n == "Remove") {
        bool removed = false;
        for (const Value& v : args) {
            if (v.isList()) {
                std::vector<Value> snap(v.list()->begin(), v.list()->end());
                for (const Value& e : snap) removed |= l->removeLast(byAppearance ? in.overlayMatch(l, e) : e);
            } else {
                removed |= l->removeLast(byAppearance                  ? in.overlayMatch(l, v)
                                         : l->role() == List::kFilters ? in.filterMatch(l, v)
                                                                       : v);
            }
        }
        out = byAppearance ? Value::number(0) : boolv(removed);
        return Status::Ok;
    }
    if (n == "RemoveAll") {
        int64_t count = 0;
        auto all = [&](const Value& e) {
            for (;;) {
                Value probe = byAppearance ? in.overlayMatch(l, e) : e;
                int64_t at = l->indexOf(probe);
                if (at < 0) break;
                l->removeAt(static_cast<uint32_t>(at));
                ++count;
            }
        };
        for (const Value& v : args) {
            if (v.isList()) {
                std::vector<Value> snap(v.list()->begin(), v.list()->end());
                for (const Value& e : snap) all(e);
            } else {
                all(v);
            }
        }
        out = Value::number(static_cast<float>(count));
        return Status::Ok;
    }
    if (n == "Find") {
        if (l->role() == List::kFilters) return in.raise(f, "operation not supported by this list");
        if (l->role() == List::kAlist) {  // a key is there or it is not
            out = Value::number(!args.empty() && l->indexOf(args[0]) >= 0 ? 1.0f : 0.0f);
            return Status::Ok;
        }
        if (args.empty()) {
            out = Value::number(0);
            return Status::Ok;
        }
        int64_t start = args.size() > 1 ? truncInt(args[1]) : 1;
        int64_t end = args.size() > 2 ? truncInt(args[2]) : 0;
        if (end < 0 || end > len + 1) return in.raise(f, "list index out of bounds");
        if (start < 0) {
            out = Value::number(0);
            return Status::Ok;
        }
        if (start < 1) start = 1;
        if (end == 0) end = len + 1;
        int64_t r = 0;
        if (const Atom* a = l->hooked() ? in.atomOf(args[0]) : nullptr;
            a && a->loc && a->loc->contents.isList() && a->loc->contents.list() != l)
            end = start;  // it only reaches over this turf
        const Value& want = args[0];
        const bool byValue = want.isList() || isMatrix(in, want) || isVector(in, want) || isPixloc(in, want);
        for (int64_t k = start; k < end && k <= len; ++k)
            if (l->at(static_cast<uint32_t>(k - 1)).bits() == args[0].bits() ||
                (args[0].isNumber() && l->at(static_cast<uint32_t>(k - 1)).isNumber() &&
                 args[0].num() == l->at(static_cast<uint32_t>(k - 1)).num()) ||
                (byValue && in.equivalent(want, l->at(static_cast<uint32_t>(k - 1))))) {
                r = k;
                break;
            }
        out = Value::number(static_cast<float>(r));
        return Status::Ok;
    }
    if (n == "Copy") {
        int64_t start = args.size() > 0 ? truncInt(args[0]) : 1;
        int64_t end = args.size() > 1 ? truncInt(args[1]) : 0;
        if (start < 0 || end < 0 || start > len + 1 || end > len + 1) return in.raise(f, "list index out of bounds");
        out = copyList(in, l, start, end);
        return Status::Ok;
    }
    if (n == "Cut") {
        if (l->role() == List::kFilters) return in.raise(f, "special list may not be cut");
        ListRange r;
        if (Status s = spliceRange(in, f, len, args, false, r); s != Status::Ok) return s;
        if (r.from < r.to) l->cut(r.from, r.to);
        out = Value();
        return Status::Ok;
    }
    if (n == "Splice") {
        const bool items = args.size() > 2;
        if (l->role() == List::kFilters || (items && l->role() == List::kAlist))
            return in.raise(f, "special list may not be %s", items ? "spliced" : "cut");
        ListRange r;
        if (Status s = spliceRange(in, f, len, args, items, r); s != Status::Ok) return s;
        std::vector<Value> add;
        for (size_t k = 2; k < args.size(); ++k)
            if (args[k].isList())
                add.insert(add.end(), args[k].list()->begin(), args[k].list()->end());
            else
                add.push_back(args[k]);
        if (r.from < r.to) l->cut(r.from, r.to);
        for (Value& v : add) {
            if (l->role() == List::kOverlays)
                appendOperator(in, l, v);
            else if (in.visTakes(l, v))
                l->insert(r.from++, std::move(v));
        }
        out = Value();
        return Status::Ok;
    }
    if (n == "Insert") {
        if (args.size() < 2) return in.raise(f, "not enough arguments");
        if (l->role() == List::kOverlays || l->role() == List::kFilters) {  // wherever it was asked to go, it goes last
            for (size_t k = 1; k < args.size(); ++k) appendOperator(in, l, args[k]);
            out = Value::number(numOf(args[0]) == 0 ? 0.0f : static_cast<float>(l->size()));
            return Status::Ok;
        }
        int64_t pos = truncInt(args[0]);
        if (pos > len + 1) return in.raise(f, "list index out of bounds");
        if (pos < 1) pos = len + 1;
        int64_t at = pos;
        for (size_t k = 1; k < args.size(); ++k) {
            const Value& v = args[k];
            if (v.isList()) {
                std::vector<Value> snap(v.list()->begin(), v.list()->end());
                for (const Value& e : snap)
                    if (in.visTakes(l, e)) l->insert(static_cast<uint32_t>(at++ - 1), e);
            } else if (in.visTakes(l, v)) {
                l->insert(static_cast<uint32_t>(at++ - 1), v);
            }
        }
        out = Value::number(static_cast<float>(at));
        return Status::Ok;
    }
    if (n == "Swap") {
        if (l->role() == List::kVerbs || l->role() == List::kOverlays || l->role() == List::kFilters)
            return in.raise(f, "swap not allowed for this list");
        int64_t a = args.empty() ? 0 : truncInt(args[0]), b = args.size() < 2 ? 0 : truncInt(args[1]);
        if (a < 1 || b < 1 || a > len || b > len) return in.raise(f, "list index out of bounds");
        l->swap(static_cast<uint32_t>(a - 1), static_cast<uint32_t>(b - 1));
        out = Value();
        return Status::Ok;
    }
    if (n == "Join") {
        std::string glue = args.size() > 0 ? in.toText(args[0]) : "";
        int64_t start = args.size() > 1 ? truncInt(args[1]) : 1;
        int64_t end = args.size() > 2 ? truncInt(args[2]) : 0;
        if (start == 0) start = end = len + 1;
        if (start < 0) start = std::max<int64_t>(1, len + 1 + start);
        if (end <= 0) end = len + 1 + end;
        end = std::min<int64_t>(end, len + 1);
        std::string s;
        bool first = true;
        for (int64_t k = start; k < end && k <= len; ++k) {
            if (!first) s += glue;
            first = false;
            s += labelOf(in, l->at(static_cast<uint32_t>(k - 1)));
        }
        out = in.str(s);
        return Status::Ok;
    }
    handled = false;
    return Status::Ok;
}

namespace {

// values_sum / values_product / values_dot / values_cut_*: arithmetic over the associated values of a list's elements
// (the elements themselves are not read). A missing or non-numeric association is the identity for sum and
// product, 0 for dot and the cuts. dot pairs elements by position.
float assocNumber(List* l, const Value& e) {
    Value v = l->assocGet(e);
    return v.isNumber() ? v.num() : 0.0f;
}

template <bool Product>
Status opValuesFold(Interp&, Frame& f, const Ins&) {
    Value lv = f.pop();
    float acc = Product ? 1.0f : 0.0f;
    if (lv.isList())
        for (const Value& e : *lv.list()) {
            Value v = lv.list()->assocGet(e);
            if (!v.isNumber()) continue;
            if (Product)
                acc *= v.num();
            else
                acc += v.num();
        }
    f.push(Value::number(acc));
    return Status::Ok;
}

Status opValuesDot(Interp&, Frame& f, const Ins&) {
    Value bv = f.pop(), av = f.pop();
    float acc = 0;
    if (av.isList() && bv.isList())  // each element of the first list against the second list's value for the same key
        for (const Value& e : *av.list()) acc += assocNumber(av.list(), e) * assocNumber(bv.list(), e);
    f.push(Value::number(acc));
    return Status::Ok;
}

// The number of entries cut. A bound that is not a number is 0.
template <bool Over>
Status opValuesCut(Interp&, Frame& f, const Ins&) {
    Value inclusive = f.pop(), bound = f.pop(), lv = f.pop();
    const bool inc = numOf(inclusive) != 0;
    float b = bound.isNumber() ? bound.num() : 0.0f;
    float cut = 0;
    if (lv.isList() && lv.list()->hasAssoc())
        for (uint32_t k = lv.list()->size(); k-- > 0;) {
            const Value a = lv.list()->assocGet(lv.list()->at(k));
            const float v = a.isNumber() ? a.num() : NAN;  // what is not a number goes too
            if (Over ? !(v < b || (!inc && v == b)) : !(v > b || (!inc && v == b))) {
                lv.list()->removeAt(k);
                ++cut;
            }
        }
    f.push(Value::number(cut));
    return Status::Ok;
}

}  // namespace

void registerListOps() {
    reg(0x188, opValuesFold<false>, "VALUES_SUM");
    reg(0x189, opValuesFold<true>, "VALUES_PRODUCT");
    reg(0x18a, opValuesDot, "VALUES_DOT");
    reg(0x18b, opValuesCut<false>, "VALUES_CUT_UNDER");
    reg(0x18c, opValuesCut<true>, "VALUES_CUT_OVER");
    reg(OP_LGET, opLGet, "LGET");
    reg(OP_LSET, opLSet, "LSET");
    reg(OP_NEWLIST, opNewList, "NEWLIST");
    reg(OP_NEWLISTN, opNewListSized, "NEWLISTN");
    reg(OP_NEWLISTA, opNewListAssoc, "NEWLISTA");
    reg(0x17c, opNewAlist, "NEWALIST");
    reg(OP_IN, opIn, "INOP");
    reg(OP_SETMODE, opSetMode, "SETMODE");
    reg(OP_MODEDISP, opModeDispatch, "MODEDISP");
    reg(OP_ENUMPUSH, opEnumPush, "ENUMPUSH");
    reg(OP_ENUMPOP, opEnumPop, "ENUMPOP");
    reg(0x17e, opAssocFetch, "ASSOCFETCH");
    reg(0x147, opIsList, "ISLIST");
}

}  // namespace within::vm
