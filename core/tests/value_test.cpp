#include <cmath>

#include "core/datum.h"
#include "core/heap.h"
#include "test.h"

using namespace within;

TEST(size_and_null) {
    CHECK_EQ(sizeof(Value), size_t(8));
    Value v;
    CHECK(v.isNull());
    CHECK(!v.isHeap());
    CHECK(v.tag() == Tag::Null);
    CHECK(!truthy(v));
}

// f32 is exact, not a double in disguise: DM numbers are single precision.
TEST(number_is_exact_f32) {
    for (float f : {0.0f, -0.0f, 1.0f, 3.5f, 1e38f, 1.17549435e-38f, 16777216.0f, 0.1f}) {
        Value v = Value::number(f);
        CHECK(v.isNumber());
        CHECK(!v.isHeap());
        CHECK_EQ(std::bit_cast<uint32_t>(v.num()), std::bit_cast<uint32_t>(f));
    }
    CHECK(std::isnan(Value::number(std::nanf("")).num()));
    CHECK(truthy(Value::number(-1.0f)));
    CHECK(!truthy(Value::number(0.0f)));
    CHECK(!truthy(Value::number(-0.0f)));
}

// Bits differ although DM says -0 == 0: identical() is not the number comparison.
TEST(identical_is_bits) {
    CHECK(!Value::number(0.0f).identical(Value::number(-0.0f)));
    CHECK(Value::number(2.0f).identical(Value::number(2.0f)));
    CHECK(!Value::number(0.0f).identical(Value()));
}

TEST(immediate_kinds) {
    Value t = Value::immediate(Tag::Turf, 0x123456);
    CHECK(t.tag() == Tag::Turf);
    CHECK_EQ(t.immediateId(), uint32_t(0x123456));
    CHECK(!t.isHeap());
    Value copy = t;
    CHECK(copy.identical(t));
}

TEST(copy_move_counts) {
    Heap h;
    Value a = h.newList();
    HeapObject* o = a.ptr();
    CHECK_EQ(o->rc, uint32_t(1));
    {
        Value b = a;
        CHECK_EQ(o->rc, uint32_t(2));
        Value c = std::move(b);
        CHECK_EQ(o->rc, uint32_t(2));
        CHECK(b.isNull());
        Value d;
        d = c;
        CHECK_EQ(o->rc, uint32_t(3));
        Value& alias = d;
        d = alias;
        CHECK_EQ(o->rc, uint32_t(3));
    }
    CHECK_EQ(o->rc, uint32_t(1));
    CHECK(a.tag() == Tag::List);
    CHECK(a.list() == reinterpret_cast<List*>(o));
}

TEST(strings_truthiness_and_tag) {
    Heap h;
    CHECK(!truthy(h.str("")));
    CHECK(truthy(h.str("0")));
    CHECK(h.str("x").isString());
    CHECK(h.str("x").isHeap());
    CHECK_EQ(dmRefcount(h.str("x")), uint32_t(0));
}

TEST_MAIN
