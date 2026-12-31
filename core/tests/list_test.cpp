#include <algorithm>
#include <chrono>
#include <random>
#include <vector>

#include "core/datum.h"
#include "core/heap.h"
#include "test.h"

using namespace within;

static Value N(float f) { return Value::number(f); }

TEST(empty_list_owns_nothing) {
    Heap h;
    Value v = h.newList();
    CHECK_EQ(v.list()->capacity(), uint32_t(0));
    CHECK_EQ(sizeof(List), size_t(40));
}

TEST(list_id_zero_is_reserved) {
    Heap h;
    Value v = h.newList();
    CHECK_EQ(v.ptr()->id(), uint32_t(1));
}

TEST(append_insert_set_remove) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    for (int i = 0; i < 100; ++i) l->append(N(float(i)));
    CHECK_EQ(l->size(), uint32_t(100));
    l->insert(0, N(-1));
    CHECK_EQ(l->at(0).num(), -1.0f);
    CHECK_EQ(l->at(1).num(), 0.0f);
    l->insert(101, N(1000));
    CHECK_EQ(l->at(101).num(), 1000.0f);
    l->set(1, N(7));
    CHECK(l->removeAt(50));
    CHECK_EQ(l->size(), uint32_t(101));
    CHECK(!l->removeAt(5000));
    l->resize(3);
    CHECK_EQ(l->size(), uint32_t(3));
    l->resize(5);
    CHECK(l->at(4).isNull());
}

// `L -= x` takes the LAST copy.
TEST(remove_last_occurrence) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    Value a = h.str("a"), b = h.str("b");
    l->append(a);
    l->append(b);
    l->append(a);
    CHECK(l->removeLast(a));
    CHECK_EQ(l->size(), uint32_t(2));
    CHECK(l->at(0).identical(a));
    CHECK(l->at(1).identical(b));
    CHECK(!l->removeLast(h.str("z")));
}

// Every list slot is a reference; duplicates count.
TEST(each_slot_counts) {
    Heap h;
    Value d = h.newList();
    Value outer = h.newList();
    outer.list()->append(d);
    outer.list()->append(d);
    outer.list()->append(d);
    CHECK_EQ(dmRefcount(d), uint32_t(3));
    outer.list()->cut(0, 2);
    CHECK_EQ(dmRefcount(d), uint32_t(1));
}

TEST(sweep_only_notifies_lists_that_lose_a_reference) {
    Heap h;
    Value target = h.newList(), elements = h.newList(), values = h.newList(), other = h.newList();
    elements.list()->append(target);
    elements.list()->append(target);
    values.list()->assocSet(N(1), target);
    other.list()->assocSet(N(1), N(2));
    elements.list()->hook();
    values.list()->track();
    other.list()->track();

    std::vector<const List*> touched;
    h.hooks.ctx = &touched;
    h.hooks.listTouched = [](void* ctx, const List* l) { static_cast<std::vector<const List*>*>(ctx)->push_back(l); };
    // Keep an extra root so the sweep has to visit every list, regardless of table order.
    Value root = target;
    h.sweepReferences(target.ptr(), 1);
    h.hooks = {};
    CHECK_EQ(touched.size(), size_t(2));
    CHECK_EQ(std::count(touched.begin(), touched.end(), elements.list()), 1);
    CHECK_EQ(std::count(touched.begin(), touched.end(), values.list()), 1);
    CHECK(elements.list()->at(0).isNull() && elements.list()->at(1).isNull());
    CHECK(values.list()->assocHas(N(1)) && values.list()->assocGet(N(1)).isNull());
    CHECK_EQ(other.list()->assocGet(N(1)).num(), 2.0f);
    CHECK_EQ(target.ptr()->rc, 2u);
}

TEST(assoc_key_counts_once_value_counts_once) {
    Heap h;
    Value key = h.newList();
    Value val = h.newList();
    Value l = h.newList();
    l.list()->assocSet(key, val);
    CHECK_EQ(l.list()->size(), uint32_t(1));
    CHECK(l.list()->at(0).identical(key));
    CHECK_EQ(dmRefcount(key), uint32_t(1));  // the element, not the table
    CHECK_EQ(dmRefcount(val), uint32_t(1));
    CHECK(l.list()->assocGet(key).identical(val));
    Value second = h.newList();
    l.list()->assocSet(key, second);
    CHECK_EQ(dmRefcount(val), uint32_t(0));
    CHECK_EQ(l.list()->size(), uint32_t(1));
}

TEST(replacing_a_key_drops_its_association) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    Value a = h.str("a"), b = h.str("b"), z = h.str("z");
    l->assocSet(a, N(1));
    l->assocSet(b, N(2));
    l->set(0, z);
    CHECK(l->assocGet(a).isNull());
    CHECK(l->assocGet(z).isNull());
    CHECK_EQ(l->assocGet(b).num(), 2.0f);
    l->assocSet(z, N(9));
    CHECK_EQ(l->size(), uint32_t(2));
    CHECK_EQ(l->assocGet(z).num(), 9.0f);
}

TEST(removing_one_copy_drops_the_association) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    Value a = h.str("a"), b = h.str("b");
    l->assocSet(a, N(1));
    l->assocSet(b, N(2));
    l->append(a);
    CHECK_EQ(l->size(), uint32_t(3));
    CHECK_EQ(l->assocGet(a).num(), 1.0f);
    CHECK(l->removeLast(a));
    CHECK(l->assocGet(a).isNull());
    CHECK(l->indexOf(a) == 0);
    CHECK(l->removeLast(a));
    CHECK(l->indexOf(a) == -1);
}

TEST(cut_clears_associations) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    Value a = h.str("a");
    l->assocSet(a, N(1));
    l->resize(0);
    CHECK(l->assocGet(a).isNull());
    l->append(a);
    CHECK(l->assocGet(a).isNull());
}

TEST(insert_keeps_associations) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    Value a = h.str("a");
    l->assocSet(a, N(1));
    l->insert(0, h.str("n"));
    CHECK_EQ(l->assocGet(a).num(), 1.0f);
}

// json_encode tells these apart, so an absent association is not a null one.
TEST(null_association_differs_from_none) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    Value a = h.str("a"), b = h.str("b");
    l->append(a);
    l->append(b);
    CHECK(!l->assocHas(a));
    l->assocSet(a, Value());
    CHECK(l->assocHas(a));
    CHECK(!l->assocHas(b));
    CHECK_EQ(l->size(), uint32_t(2));
}

// A keyed list past the linear form, with deletions, against a model.
TEST(big_assoc_matches_model) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    std::vector<Value> keys;
    for (int i = 0; i < 2000; ++i) keys.push_back(h.str("k" + std::to_string(i)));
    for (int i = 0; i < 2000; ++i) l->assocSet(keys[size_t(i)], N(float(i)));
    for (int i = 0; i < 2000; i += 2) CHECK(l->removeLast(keys[size_t(i)]));
    CHECK_EQ(l->size(), uint32_t(1000));
    for (int i = 0; i < 2000; ++i) {
        Value got = l->assocGet(keys[size_t(i)]);
        if (i % 2)
            CHECK_EQ(got.num(), float(i));
        else
            CHECK(got.isNull());
    }
    for (int i = 0; i < 2000; i += 2) l->assocSet(keys[size_t(i)], N(float(i + 1)));
    CHECK_EQ(l->size(), uint32_t(2000));
    CHECK_EQ(l->assocGet(keys[10]).num(), 11.0f);
}

// New keys must not scan the elements.
TEST(new_keys_are_not_quadratic) {
    Heap h;
    Value v = h.newList();
    std::vector<Value> keys;
    constexpr int n = 200000;
    keys.reserve(n);
    for (int i = 0; i < n; ++i) keys.push_back(h.str("k" + std::to_string(i)));
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < n; ++i) v.list()->assocSet(keys[size_t(i)], N(1));
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0);
    CHECK(ms.count() < 3000);
}

// Emptying from the front is an SS13 area walk: 400k elements, must not memmove each time.
TEST(front_removal_is_linear) {
    Heap h;
    Value v = h.newList();
    constexpr uint32_t n = 400000;
    for (uint32_t i = 0; i < n; ++i) v.list()->append(N(float(i)));
    auto t0 = std::chrono::steady_clock::now();
    while (v.list()->size()) v.list()->removeAt(0);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0);
    CHECK(ms.count() < 1000);
    v.list()->append(N(1));
    CHECK_EQ(v.list()->size(), uint32_t(1));
}

TEST(head_gap_reused_before_growing) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    for (int i = 0; i < 8; ++i) l->append(N(float(i)));
    uint32_t cap = l->capacity();
    for (int i = 0; i < 4; ++i) l->removeAt(0);
    for (int i = 0; i < 4; ++i) l->append(N(float(100 + i)));
    CHECK_EQ(l->capacity(), cap);
    CHECK_EQ(l->at(0).num(), 4.0f);
    CHECK_EQ(l->at(7).num(), 103.0f);
}

TEST_MAIN

TEST(swap_keeps_associations_with_their_keys) {
    Heap h;
    Value v = h.newList();
    List* l = v.list();
    Value a = h.str("a"), b = h.str("b"), c = h.str("c");
    l->assocSet(a, N(1));
    l->assocSet(b, N(2));
    l->assocSet(c, N(3));
    l->swap(0, 2);
    CHECK(l->at(0).identical(c));
    CHECK(l->at(2).identical(a));
    CHECK_EQ(l->assocGet(a).num(), 1.0f);
    CHECK_EQ(l->assocGet(c).num(), 3.0f);
}

namespace {
struct ValLog {
    Heap* h;
    std::vector<uint32_t> ids;
};
}  // namespace

TEST(association_values_free_in_descending_key_id_order) {
    Heap h;
    ValLog log{&h, {}};
    h.hooks.ctx = &log;
    h.hooks.datumZero = [](void* c, Datum* d) {
        auto* l = static_cast<ValLog*>(c);
        l->ids.push_back(d->id());
        l->h->destroyDatum(d);
    };
    {
        ObjType t;
        t.vmHandlesZero = true;
        // Key text ids ascend with creation; the keys are written in a different order.
        Value k0 = h.str("k_zero"), k1 = h.str("k_one"), k2 = h.str("k_two");
        Value v0 = h.newDatum(&t), v1 = h.newDatum(&t), v2 = h.newDatum(&t);
        uint32_t i0 = v0.ptr()->id(), i1 = v1.ptr()->id(), i2 = v2.ptr()->id();
        Value l = h.newList();
        l.list()->assocSet(k1, v1);
        l.list()->assocSet(k2, v2);
        l.list()->assocSet(k0, v0);
        v0 = Value();
        v1 = Value();
        v2 = Value();
        l = Value();
        CHECK_EQ(log.ids.size(), size_t(3));
        if (log.ids.size() == 3) {
            CHECK_EQ(log.ids[0], i2);
            CHECK_EQ(log.ids[1], i1);
            CHECK_EQ(log.ids[2], i0);
        }
    }
    h.hooks.datumZero = nullptr;
}
