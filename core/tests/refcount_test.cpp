#include <map>
#include <string>
#include <vector>

#include "core/datum.h"
#include "core/heap.h"
#include "test.h"

using namespace within;

static Value N(float f) { return Value::number(f); }

// Stands in for the VM: a Del() per object, named, that logs and may misbehave.
struct World {
    Heap heap;
    std::vector<std::string> log;
    std::map<Datum*, std::string> names;
    enum class Mode { Super, NoSuper, Revive };
    Mode mode = Mode::Super;
    Value revived;
    uint32_t rcInDel = 0;

    World() {
        heap.hooks.ctx = this;
        heap.hooks.datumZero = [](void* c, Datum* d) {
            auto* w = static_cast<World*>(c);
            w->rcInDel = d->rc;
            w->log.push_back("Del " + w->names[d]);
            if (w->mode == Mode::Revive) {
                w->revived = Value::of(d);
                return;
            }
            if (w->mode == Mode::Super) w->heap.destroyDatum(d);
        };
    }
    Value make(ObjType* t, const std::string& name) {
        t->vmHandlesZero = true;
        Value v = heap.newDatum(t);
        names[v.datum()] = name;
        return v;
    }
    std::string order() const {
        std::string s;
        for (const std::string& l : log) s += l + ";";
        return s;
    }
};

// The check this foundation is built around: not "eventually", not "after a scan" but before the
// assignment that dropped the last reference has returned.
TEST(last_reference_frees_right_then) {
    World w;
    ObjType t;
    Value d = w.make(&t, "local");
    CHECK_EQ(w.heap.liveDatums(), size_t(1));
    CHECK(w.log.empty());
    d = Value();
    CHECK_EQ(w.order(), std::string("Del local;"));
    CHECK_EQ(w.heap.liveDatums(), size_t(0));
    CHECK_EQ(w.heap.heldDatums(), size_t(0));
}

TEST(list_string_and_nested_freed_right_then) {
    Heap h;
    Value l = h.newList();
    Value inner = h.newList();
    inner.list()->append(h.str("only here"));
    l.list()->append(std::move(inner));
    CHECK_EQ(h.liveLists(), size_t(2));
    CHECK_EQ(h.strings().size(), size_t(1));
    l = Value();
    CHECK_EQ(h.liveLists(), size_t(0));
    CHECK_EQ(h.strings().size(), size_t(0));
}

TEST(del_sees_the_sentinel) {
    World w;
    ObjType t;
    Value d = w.make(&t, "x");
    d = Value();
    CHECK_EQ(w.rcInDel, kDyingRc);
}

// p1 "E": list(el1,el2,el3); L = null -> el3, el2, el1.
TEST(list_releases_last_to_first) {
    World w;
    ObjType t;
    Value l = w.heap.newList();
    for (const char* n : {"el1", "el2", "el3"}) l.list()->append(w.make(&t, n));
    l = Value();
    CHECK_EQ(w.order(), std::string("Del el3;Del el2;Del el1;"));
}

// p2 "I1": L.Cut(2,4) on a,b,c,d -> c, b. The list is already short when the first Del runs.
TEST(cut_releases_last_to_first) {
    World w;
    ObjType t;
    Value l = w.heap.newList();
    for (const char* n : {"a", "b", "c", "d"}) l.list()->append(w.make(&t, n));
    l.list()->cut(1, 3);
    CHECK_EQ(w.order(), std::string("Del c;Del b;"));
    CHECK_EQ(l.list()->size(), uint32_t(2));
}

// Association values go before keys, later entries first.
TEST(association_values_before_elements) {
    World w;
    ObjType t;
    Value l = w.heap.newList();
    l.list()->assocSet(w.heap.str("k1"), w.make(&t, "kv1"));
    l.list()->assocSet(w.heap.str("k2"), w.make(&t, "kv2"));
    l = Value();
    CHECK_EQ(w.order(), std::string("Del kv2;Del kv1;"));

    w.log.clear();
    Value m = w.heap.newList();
    m.list()->assocSet(w.make(&t, "key"), w.make(&t, "val"));
    m = Value();
    CHECK_EQ(w.order(), std::string("Del val;Del key;"));
}

// p2 "D": `gh = new("new")` -> old's Del already reads gh == new.
TEST(assignment_stores_before_release) {
    World w;
    ObjType t;
    static Value* slot;
    Value gh = w.make(&t, "old");
    slot = &gh;
    bool sawNew = false;
    static bool* saw;
    saw = &sawNew;
    w.heap.hooks.datumZero = [](void* c, Datum* d) {
        auto* wd = static_cast<World*>(c);
        *saw = !slot->isNull() && slot->datum() != d;
        wd->heap.destroyDatum(d);
    };
    gh = w.make(&t, "new");
    CHECK(sawNew);
    gh = Value();
}

// p3: vars written c, a, d, b on a type declaring a, b, c, d die d, c, b, a.
TEST(vars_release_last_slot_first) {
    World w;
    ObjType t;
    std::vector<Value> names;
    for (const char* n : {"a", "b", "c", "d"}) {
        names.push_back(w.heap.str(n));
        t.declare(names.back(), Value());
    }
    Value h = w.make(&t, "h");
    ObjType leaf;
    for (int s : {2, 0, 3, 1}) h.datum()->set(uint16_t(s), w.make(&leaf, std::string(1, char('a' + s))));
    h = Value();
    CHECK_EQ(w.order(), std::string("Del h;Del d;Del c;Del b;Del a;"));
}

// p2 "F": outer before inner, inner under outer's ..().
TEST(chain_runs_outer_then_inner) {
    World w;
    ObjType t;
    Value nameS = w.heap.str("next");
    uint16_t next = t.declare(nameS, Value());
    Value a = w.make(&t, "outer");
    a.datum()->set(next, w.make(&t, "inner"));
    a = Value();
    CHECK_EQ(w.order(), std::string("Del outer;Del inner;"));
}

// p1 "D": a cycle is never collected and its Del never fires. A collector here would be wrong.
TEST(cycles_are_not_collected) {
    World w;
    ObjType t;
    Value nameS = w.heap.str("other");
    uint16_t other = t.declare(nameS, Value());
    {
        Value a = w.make(&t, "cycA");
        Value b = w.make(&t, "cycB");
        a.datum()->set(other, b);
        b.datum()->set(other, a);
    }
    {
        Value s = w.make(&t, "self");
        s.datum()->set(other, s);
    }
    {
        Value l = w.heap.newList();
        l.list()->append(N(1));
        l.list()->set(0, l);
        l.list()->append(w.make(&t, "in-cyclic-list"));
    }
    CHECK(w.log.empty());
    CHECK_EQ(w.heap.liveDatums(), size_t(4));
}

// p2 "A": Del without ..() on a zero count. Alive, sentinel stays, and dropping it again runs nothing.
TEST(zero_del_without_super_leaves_a_zombie) {
    World w;
    w.mode = World::Mode::NoSuper;
    ObjType t;
    Value d = w.make(&t, "x");
    uint32_t id = d.ptr()->id();
    d = Value();
    CHECK_EQ(w.order(), std::string("Del x;"));
    HeapObject* o = w.heap.byId(Tag::Datum, id);
    CHECK(o != nullptr);
    CHECK_EQ(o->rc, kDyingRc);
    {
        Value again = Value::of(o);
        CHECK_EQ(o->rc, kDyingRc + 1);
    }
    CHECK_EQ(w.log.size(), size_t(1));
}

// p1 "I": Del stores src in a global. It lives, with the sentinel under the count, and never again
// reaches zero.
TEST(revived_object_never_dels_twice) {
    World w;
    w.mode = World::Mode::Revive;
    ObjType t;
    Value d = w.make(&t, "rv");
    d = Value();
    CHECK(!w.revived.isNull());
    CHECK_EQ(w.revived.ptr()->rc, kDyingRc + 1);
    w.revived = Value();
    CHECK_EQ(w.log.size(), size_t(1));
    CHECK_EQ(w.heap.liveDatums(), size_t(1));
}

// p2 "M","J": explicit del with other holders. They read null afterwards, in place.
TEST(destroy_nulls_every_reference) {
    World w;
    ObjType t;
    Value nameS = w.heap.str("v");
    uint16_t v = t.declare(nameS, Value());
    Value target = w.make(&t, "hard");
    Value holder = w.make(&t, "holder");
    holder.datum()->set(v, target);
    Value list = w.heap.newList();
    list.list()->append(N(1));
    list.list()->append(target);
    Value global = target;
    static Value* root;
    root = &global;
    w.heap.hooks.visitRoots = [](void*, SlotFn fn, void* ctx) { fn(ctx, *root); };

    Datum* d = target.datum();
    w.heap.destroyDatum(d, 1);  // `target` is the caller's own hold
    CHECK(global.isNull());
    CHECK(holder.datum()->get(v).isNull());
    CHECK_EQ(list.list()->size(), uint32_t(2));
    CHECK(list.list()->at(1).isNull());
    CHECK(d->deleted());
    CHECK(w.heap.byId(Tag::Datum, d->id()) == nullptr);
    CHECK_EQ(w.heap.heldDatums(), size_t(2));
    target = Value();  // the freed object's last hold
    CHECK_EQ(w.heap.heldDatums(), size_t(1));
    w.heap.hooks.visitRoots = nullptr;
}

// p4 "a4": del of a key: the element stays as null, the association goes.
TEST(destroy_of_a_key_nulls_element_and_drops_value) {
    World w;
    ObjType t;
    Value key = w.make(&t, "key");
    Value val = w.make(&t, "val");
    Value l = w.heap.newList();
    l.list()->assocSet(key, val);
    val = Value();
    CHECK(w.log.empty());
    w.heap.destroyDatum(key.datum(), 1);
    CHECK_EQ(w.order(), std::string("Del val;"));
    CHECK_EQ(l.list()->size(), uint32_t(1));
    CHECK(l.list()->at(0).isNull());
    CHECK(l.list()->assocGet(Value()).isNull());
}

// The sweep stops as soon as the count says nothing remains: count the visits.
TEST(sweep_stops_when_the_count_is_satisfied) {
    World w;
    ObjType t;
    Value target = w.make(&t, "t");
    std::vector<Value> lists;
    for (int i = 0; i < 1000; ++i) lists.push_back(w.heap.newList());
    lists[3].list()->append(target);
    static int roots;
    roots = 0;
    w.heap.hooks.visitRoots = [](void*, SlotFn, void*) { ++roots; };
    w.heap.destroyDatum(target.datum(), 1);
    CHECK_EQ(roots, 1);
    CHECK(lists[3].list()->at(0).isNull());

    // With no other holder the world is not walked at all.
    roots = 0;
    Value lone = w.make(&t, "lone");
    w.heap.destroyDatum(lone.datum(), 1);
    CHECK_EQ(roots, 0);
    w.heap.hooks.visitRoots = nullptr;
}

// Every holder is found whatever order the walk takes: a list, a datum var, a list the previous del() also
// found (it is tried first), and the count is exact afterwards.
TEST(sweep_finds_every_holder_in_lists_and_datums) {
    World w;
    ObjType t;
    Value nameS = w.heap.str("v");
    uint16_t v = t.declare(nameS, Value());
    Value reg = w.heap.newList();
    Value holder = w.make(&t, "holder");
    std::vector<Value> filler;
    for (int i = 0; i < 200; ++i) filler.push_back(w.make(&t, "f"));
    for (int round = 0; round < 3; ++round) {
        Value target = w.make(&t, "t");
        reg.list()->append(target);
        reg.list()->append(target);
        holder.datum()->set(v, target);
        Value other = w.heap.newList();
        other.list()->append(target);
        uint64_t before = w.heap.sweeps();
        w.heap.destroyDatum(target.datum(), 1);
        CHECK_EQ(w.heap.sweeps(), before + 1);
        CHECK(reg.list()->at(0).isNull());
        CHECK(reg.list()->at(1).isNull());
        CHECK(holder.datum()->get(v).isNull());
        CHECK(other.list()->at(0).isNull());
        CHECK_EQ(target.datum()->rc, 1u);  // the caller's
        reg.list()->resize(0);
    }
}

// A world with many more lists and turfs than anything else, as a game has: the walk reaches what an image or a datum
// holds before those two tables.
TEST(sweep_looks_at_the_small_tables_first) {
    Heap h;
    ObjType t;
    uint16_t v = t.declare(h.str("v"), Value());
    for (Tag k : {Tag::Turf, Tag::Image, Tag::Obj}) h.registerDatumKind(k, sizeof(Datum));
    std::vector<Value> big, small;
    for (int i = 0; i < 100000; ++i) {
        big.push_back(h.newList());
        big.push_back(h.newDatum(&t, Tag::Turf));
    }
    for (int i = 0; i < 1000; ++i) small.push_back(h.newDatum(&t, i % 2 ? Tag::Image : Tag::Datum));
    constexpr uint64_t kHints = 16;
    uint64_t smallIds = 0;
    auto entries = [&](const Value& target) {
        smallIds = h.table(Tag::Image).bound() + h.table(Tag::Datum).bound() + h.table(Tag::Obj).bound();
        uint64_t before = h.sweepEntries();
        h.destroyDatum(target.datum(), 1);
        CHECK_EQ(target.datum()->rc, 1u);  // the caller's
        return h.sweepEntries() - before;
    };

    Value target = h.newDatum(&t, Tag::Obj);
    small[999].datum()->set(v, target);
    CHECK(entries(target) <= smallIds + kHints);
    CHECK(small[999].datum()->get(v).isNull());

    // Held by a list alone, the newest, then the oldest.
    target = h.newDatum(&t, Tag::Obj);
    List* newest = big[big.size() - 2].list();
    newest->append(target);
    CHECK(entries(target) <= smallIds + kHints + 1);
    CHECK(newest->at(0).isNull());
    target = h.newDatum(&t, Tag::Obj);
    big[0].list()->append(target);
    CHECK(entries(target) > 100000);
    CHECK(big[0].list()->at(0).isNull());

    // Held from three tables, the turfs last.
    target = h.newDatum(&t, Tag::Obj);
    small[501].datum()->set(v, target);
    big[1000].list()->append(target);
    big[1001].datum()->set(v, target);
    CHECK(entries(target) > 100000);
    CHECK(small[501].datum()->get(v).isNull());
    CHECK(big[1000].list()->at(0).isNull());
    CHECK(big[1001].datum()->get(v).isNull());
}

// Big tables are looked at in parts by several threads: every holder is found wherever it is, the walk ends at the last
// of them, and one that comes after it is not looked at.
TEST(sweep_in_parts_finds_every_holder_and_stops_at_the_last) {
    Heap h;
    ObjType t;
    uint16_t v = t.declare(h.str("v"), Value());
    for (Tag k : {Tag::Turf, Tag::Obj}) h.registerDatumKind(k, sizeof(Datum));
    std::vector<Value> lists, turfs;
    for (int i = 0; i < 150000; ++i) {
        lists.push_back(h.newList());
        turfs.push_back(h.newDatum(&t, Tag::Turf));
    }
    for (int round = 0; round < 60; ++round) {
        Value target = h.newDatum(&t, Tag::Obj);
        std::vector<uint32_t> at;
        for (uint32_t i = 0, k = uint32_t(round) * 7919 + 1; i < 40; ++i) at.push_back(k = (k * 48271u + 11) % 150000);
        const bool turfsToo = round % 2;
        uint32_t last = 150000;  // the lists go newest first
        for (uint32_t i : at) {
            lists[i].list()->append(target);
            if (turfsToo) turfs[i].datum()->set(v, target);
            last = std::min(last, i);
        }
        const uint64_t before = h.sweepEntries();
        h.destroyDatum(target.datum(), 1);
        CHECK_EQ(target.datum()->rc, 1u);
        for (uint32_t i : at) {
            CHECK(lists[i].list()->at(lists[i].list()->size() - 1).isNull());
            if (turfsToo) CHECK(turfs[i].datum()->get(v).isNull());
        }
        if (!turfsToo) CHECK(h.sweepEntries() - before <= 150000 - last + h.table(Tag::Obj).bound() + 16 + 1);
    }
}

// What several lists held under a deleted key goes in ascending order of the lists' ids, whichever list the walk
// found first: a list of the last sweep is tried before the others.
TEST(values_under_a_deleted_key_go_in_order_of_their_lists) {
    World w;
    ObjType t;
    std::vector<Value> lists;
    for (int i = 0; i < 4; ++i) lists.push_back(w.heap.newList());
    for (int alone : {2, 0, 3}) {
        Value key = w.make(&t, "key");
        lists[size_t(alone)].list()->assocSet(key, w.make(&t, "alone"));
        w.heap.destroyDatum(key.datum(), 1);
        key = w.make(&t, "key");
        for (int i : {1, 3, 0, 2}) lists[size_t(i)].list()->assocSet(key, w.make(&t, std::to_string(i)));
        w.log.clear();
        w.heap.destroyDatum(key.datum(), 1);
        CHECK_EQ(w.order(), std::string("Del 0;Del 1;Del 2;Del 3;"));
    }
}

TEST(a_self_reference_needs_no_walk) {
    World w;
    ObjType t;
    Value nameS = w.heap.str("v");
    uint16_t v = t.declare(nameS, Value());
    Value s = w.make(&t, "s");
    s.datum()->set(v, s);
    static int roots;
    roots = 0;
    w.heap.hooks.visitRoots = [](void*, SlotFn, void*) { ++roots; };
    w.heap.destroyDatum(s.datum(), 1);
    CHECK_EQ(roots, 0);
    w.heap.hooks.visitRoots = nullptr;
}

TEST(deep_chain_does_not_recurse) {
    Heap h;
    ObjType t;
    Value nameS = h.str("next");
    uint16_t next = t.declare(nameS, Value());
    constexpr int n = 2000000;
    Value head = h.newDatum(&t);
    Value tail = head;
    for (int i = 0; i < n; ++i) {
        Value nx = h.newDatum(&t);
        tail.datum()->set(next, nx);
        tail = std::move(nx);
    }
    tail = Value();
    CHECK_EQ(h.liveDatums(), size_t(n + 1));
    head = Value();
    CHECK_EQ(h.liveDatums(), size_t(0));
}

// The hook is installed, as in the real server, but these types have no Del() override.
TEST(deep_chain_with_hooks_installed_does_not_call_out) {
    World w;
    ObjType t;
    Value nameS = w.heap.str("next");
    uint16_t next = t.declare(nameS, Value());
    Value head = w.heap.newDatum(&t);
    Value tail = head;
    for (int i = 0; i < 2000000; ++i) {
        Value nx = w.heap.newDatum(&t);
        tail.datum()->set(next, nx);
        tail = std::move(nx);
    }
    tail = Value();
    head = Value();
    CHECK(w.log.empty());
    CHECK_EQ(w.heap.liveDatums(), size_t(0));
}

TEST(deep_list_nesting_does_not_recurse) {
    Heap h;
    constexpr int n = 2000000;
    Value head = h.newList();
    Value tail = head;
    for (int i = 0; i < n; ++i) {
        Value nx = h.newList();
        tail.list()->append(nx);
        tail = std::move(nx);
    }
    tail = Value();
    head = Value();
    CHECK_EQ(h.liveLists(), size_t(0));
}

// A Del() that drops other things nests, and the outer release resumes in order.
TEST(nested_release_inside_del_keeps_order) {
    World w;
    ObjType t;
    Value extra = w.make(&t, "extra");
    static Value* ex;
    ex = &extra;
    Value l = w.heap.newList();
    for (const char* n : {"a", "b"}) l.list()->append(w.make(&t, n));
    w.heap.hooks.datumZero = [](void* c, Datum* d) {
        auto* wd = static_cast<World*>(c);
        wd->log.push_back("Del " + wd->names[d]);
        if (wd->names[d] == "b") *ex = Value();
        wd->heap.destroyDatum(d);
    };
    l = Value();
    CHECK_EQ(w.order(), std::string("Del b;Del extra;Del a;"));
}

// A Del() can mutate the list being cut; the elements span is not held across it.
TEST(del_may_touch_the_list_it_is_leaving) {
    World w;
    ObjType t;
    Value l = w.heap.newList();
    static Value* lp;
    lp = &l;
    l.list()->append(w.make(&t, "a"));
    l.list()->append(N(2));
    w.heap.hooks.datumZero = [](void* c, Datum* d) {
        auto* wd = static_cast<World*>(c);
        lp->list()->append(N(3));
        wd->heap.destroyDatum(d);
    };
    l.list()->removeAt(0);
    CHECK_EQ(l.list()->size(), uint32_t(2));
    CHECK_EQ(l.list()->at(1).num(), 3.0f);
}

TEST(ids_are_recycled_lifo_for_lists) {
    Heap h;
    Value a = h.newList();
    Value b = h.newList();
    uint32_t ia = a.ptr()->id(), ib = b.ptr()->id();
    a = Value();
    b = Value();
    Value c = h.newList();
    Value d = h.newList();
    CHECK_EQ(c.ptr()->id(), ib);
    CHECK_EQ(d.ptr()->id(), ia);
}

TEST_MAIN
