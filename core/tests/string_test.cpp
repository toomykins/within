#include <algorithm>
#include <random>
#include <string>
#include <vector>

#include "core/heap.h"
#include "test.h"

using namespace within;

TEST(equal_text_is_one_object) {
    Heap h;
    std::string built = "a";
    built += "bc";
    Value a = h.str("abc");
    Value b = h.str(built);
    CHECK(a.identical(b));
    CHECK(a.str() == b.str());
    CHECK_EQ(a.ptr()->rc, uint32_t(2));
    CHECK(!a.identical(h.str("ABC")));  // `==` is case-sensitive; cmptext is the VM's
    CHECK_EQ(h.strings().size(), size_t(1));
}

TEST(view_and_terminator) {
    Heap h;
    Value s = h.str("hello");
    CHECK(s.str()->view() == "hello");
    CHECK_EQ(s.str()->len(), uint32_t(5));
    CHECK_EQ(int(s.str()->cstr()[5]), 0);
    Value e = h.str("");
    CHECK_EQ(e.str()->len(), uint32_t(0));
}

TEST(freed_on_last_reference_and_id_recycled_lifo) {
    Heap h;
    uint32_t idA, idB;
    {
        Value a = h.str("first");
        Value b = h.str("second");
        idA = a.ptr()->id();
        idB = b.ptr()->id();
        CHECK_EQ(h.strings().size(), size_t(2));
        CHECK(h.byId(Tag::String, idA) == a.ptr());
        a = Value();
        CHECK_EQ(h.strings().size(), size_t(1));
        CHECK(h.strings().find("first") == nullptr);
        CHECK(h.byId(Tag::String, idA) == nullptr);
        Value c = h.str("third");
        CHECK_EQ(c.ptr()->id(), idA);  // the id just freed
    }
    CHECK_EQ(h.strings().size(), size_t(0));
    Value d = h.str("fourth");
    (void)idB;
    CHECK(d.ptr()->id() <= idB);
}

TEST(pinned_survives_zero) {
    Heap h;
    DmString* s = h.strings().loadPinned(7, "from the dmb");
    CHECK(s->pinned());
    CHECK_EQ(s->id(), uint32_t(7));
    CHECK(h.byId(Tag::String, 7) == s);
    {
        Value v = h.str("from the dmb");
        CHECK(v.str() == s);
    }
    CHECK_EQ(s->rc, uint32_t(0));
    CHECK(h.strings().find("from the dmb") == s);
    Value v = h.str("from the dmb");
    CHECK(v.str() == s);
}

TEST(file_ids_kept_and_runtime_ids_fill_after) {
    Heap h;
    for (uint32_t i = 0; i < 100; ++i) h.strings().loadPinned(i, "s" + std::to_string(i));
    CHECK(h.byId(Tag::String, 42)->tag() == Tag::String);
    CHECK(static_cast<DmString*>(h.byId(Tag::String, 42))->view() == "s42");
    Value r = h.str("runtime");
    CHECK_EQ(r.ptr()->id(), uint32_t(100));
    // Two file ids with one text alias a single object.
    DmString* twin = h.strings().loadPinned(100 + 1, "s5");
    CHECK(twin == h.byId(Tag::String, 5));
    CHECK(h.byId(Tag::String, 101) == twin);
}

TEST(id_0xffff_is_never_issued) {
    Heap h;
    std::vector<Value> keep;
    keep.reserve(0x10002);
    for (int i = 0; i < 0x10002; ++i) {
        keep.push_back(h.str("x" + std::to_string(i)));
        CHECK(keep.back().ptr()->id() != 0xffff);
    }
    CHECK_EQ(h.table(Tag::Obj).bound(), uint32_t(0));
}

// Against a std::string model, with churn big enough to rehash and to exercise backward-shift.
TEST(churn_matches_model) {
    Heap h;
    std::mt19937 rng(12345);
    std::vector<Value> live(5000);
    std::vector<std::string> text(5000);
    size_t distinct = 0;
    for (int i = 0; i < 400000; ++i) {
        size_t k = rng() % live.size();
        if (rng() % 3 == 0) {
            live[k] = Value();
            text[k].clear();
        } else {
            std::string t = "str-" + std::to_string(rng() % 20000);
            live[k] = h.str(t);
            text[k] = t;
        }
        if (i % 50000 == 0) {
            for (size_t j = 0; j < live.size(); ++j)
                if (!live[j].isNull()) CHECK(live[j].str()->view() == text[j]);
        }
    }
    std::vector<std::string> sorted;
    for (auto& t : text)
        if (!t.empty()) sorted.push_back(t);
    std::sort(sorted.begin(), sorted.end());
    distinct = size_t(std::unique(sorted.begin(), sorted.end()) - sorted.begin());
    CHECK_EQ(h.strings().size(), distinct);
    live.clear();
    CHECK_EQ(h.strings().size(), size_t(0));
}

TEST_MAIN

TEST(engine_strings_take_no_id) {
    Heap h;
    Value a = h.str("first");
    uint32_t idA = a.ptr()->id();
    DmString* e = h.strings().pinEngine("engine only");
    CHECK(e->pinned());
    CHECK(h.strings().find("engine only") == e);
    Value b = h.str("second");
    CHECK_EQ(b.ptr()->id(), idA + 1);
}
