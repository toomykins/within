#include <memory>
#include <vector>

#include "core/datum.h"
#include "core/heap.h"
#include "test.h"

using namespace within;

static Value N(float f) { return Value::number(f); }

TEST(header_is_small) { CHECK_EQ(sizeof(Datum), size_t(40)); }

TEST(slots_inherit_and_extend) {
    Heap h;
    {
        Value name = h.str("name"), hp = h.str("hp"), armor = h.str("armor");
        ObjType base;
        uint16_t sName = base.declare(name, h.str("thing"));
        uint16_t sHp = base.declare(hp, N(100));
        ObjType child(&base);
        uint16_t sArmor = child.declare(armor, N(5));
        CHECK_EQ(child.slotOf(name.str()), sName);
        CHECK_EQ(child.slotOf(hp.str()), sHp);
        CHECK_EQ(base.slotOf(armor.str()), ObjType::kNoSlot);
        CHECK_EQ(int(sArmor), 2);
        // Re-initialising keeps the slot.
        CHECK_EQ(child.declare(hp, N(50)), sHp);
        CHECK_EQ(child.defaultAt(sHp).num(), 50.0f);
        CHECK_EQ(base.defaultAt(sHp).num(), 100.0f);
        CHECK(child.isSubtypeOf(&base));
        CHECK(!base.isSubtypeOf(&child));
    }
}

TEST(reads_default_until_written) {
    Heap h;
    {
        Value hpName = h.str("hp");
        ObjType t;
        uint16_t hp = t.declare(hpName, N(100));
        Value d = h.newDatum(&t);
        CHECK_EQ(d.datum()->writtenVars(), uint16_t(0));
        CHECK_EQ(d.datum()->get(hp).num(), 100.0f);
        d.datum()->set(hp, N(1));
        CHECK_EQ(d.datum()->get(hp).num(), 1.0f);
        CHECK_EQ(t.defaultAt(hp).num(), 100.0f);
        CHECK_EQ(d.datum()->writtenVars(), uint16_t(1));
    }
}

TEST(sparse_bag_any_write_order) {
    Heap h;
    {
        ObjType t;
        std::vector<Value> names;
        for (int i = 0; i < 40; ++i) {
            names.push_back(h.str("v" + std::to_string(i)));
            t.declare(names.back(), Value());
        }
        Value d = h.newDatum(&t);
        for (int i = 39; i >= 0; i -= 3) d.datum()->set(uint16_t(i), N(float(i)));
        for (int i = 0; i < 39; i += 3) d.datum()->set(uint16_t(i), N(float(i)));
        for (int i = 0; i < 40; ++i) {
            bool written = i % 3 == 0 || (39 - i) % 3 == 0;
            if (written)
                CHECK_EQ(d.datum()->get(uint16_t(i)).num(), float(i));
            else
                CHECK(d.datum()->get(uint16_t(i)).isNull());
        }
    }
}

TEST(var_holds_a_reference) {
    Heap h;
    {
        Value x = h.str("x");
        ObjType t;
        uint16_t s = t.declare(x, Value());
        Value d = h.newDatum(&t);
        Value l = h.newList();
        d.datum()->set(s, l);
        CHECK_EQ(dmRefcount(l), uint32_t(1));
        d.datum()->set(s, N(1));
        CHECK_EQ(dmRefcount(l), uint32_t(0));
    }
}

TEST(a_subclass_size_registers_and_zeroes) {
    struct Atom : Datum {
        Value loc;
        uint32_t x, y, z;
    };
    Heap h;
    {
        h.registerDatumKind(Tag::Image, sizeof(Atom));
        ObjType t;
        Value d = h.newDatum(&t, Tag::Image);
        CHECK(d.tag() == Tag::Image);
        CHECK_EQ(static_cast<Atom*>(d.datum())->x, uint32_t(0));
        CHECK(static_cast<Atom*>(d.datum())->loc.isNull());
    }
    CHECK_EQ(h.liveDatums(), size_t(0));
}

TEST_MAIN

namespace {
struct FreeLog {
    Heap* h;
    std::vector<uint32_t> ids;
};
}  // namespace

TEST(vars_free_in_descending_name_id_order) {
    Heap h;
    FreeLog log{&h, {}};
    h.hooks.ctx = &log;
    h.hooks.datumZero = [](void* c, Datum* d) {
        auto* l = static_cast<FreeLog*>(c);
        l->ids.push_back(d->id());
        l->h->destroyDatum(d);
    };
    {
        // Name ids ascend in creation order: lo < mid < hi. Slots are declared mid, hi, lo, so neither slot
        // order nor write order is the id order.
        Value lo = h.str("lo_name"), mid = h.str("mid_name"), hi = h.str("hi_name");
        ObjType kid;
        kid.vmHandlesZero = true;
        ObjType holder;
        uint16_t sMid = holder.declare(mid, Value()), sHi = holder.declare(hi, Value()),
                 sLo = holder.declare(lo, Value());
        Value kLo = h.newDatum(&kid), kMid = h.newDatum(&kid), kHi = h.newDatum(&kid);
        uint32_t idLo = kLo.ptr()->id(), idMid = kMid.ptr()->id(), idHi = kHi.ptr()->id();
        Value holderV = h.newDatum(&holder);
        holderV.datum()->set(sLo, kLo);
        holderV.datum()->set(sMid, kMid);
        holderV.datum()->set(sHi, kHi);
        kLo = Value();
        kMid = Value();
        kHi = Value();
        holderV = Value();
        CHECK_EQ(log.ids.size(), size_t(3));
        if (log.ids.size() == 3) {
            CHECK_EQ(log.ids[0], idHi);
            CHECK_EQ(log.ids[1], idMid);
            CHECK_EQ(log.ids[2], idLo);
        }
    }
    h.hooks.datumZero = nullptr;
}

TEST(retype_drops_vars_and_keeps_the_id) {
    Heap h;
    {
        Value n = h.str("hp");
        ObjType a, b;
        uint16_t s = a.declare(n, Value::number(1));
        b.declare(n, Value::number(9));
        Value d = h.newDatum(&a);
        uint32_t id = d.ptr()->id();
        d.datum()->set(s, Value::number(5));
        d.datum()->retype(&b);
        CHECK(d.datum()->type() == &b);
        CHECK_EQ(d.ptr()->id(), id);
        CHECK_EQ(d.datum()->writtenVars(), uint16_t(0));
        CHECK_EQ(d.datum()->get(s).num(), 9.0f);
    }
}

// A pending list takes its id when it is set, is made by the first read, and is gone with its owner either way.
TEST(pending_list_keeps_id_order_and_frees_its_id) {
    Heap h;
    {
        Value n1 = h.str("a"), n2 = h.str("b");
        ObjType t;
        uint16_t a = t.declare(n1, Value()), b = t.declare(n2, Value());
        Value d = h.newDatum(&t);
        d.datum()->setPendingList(a);
        Value eager = h.newList();  // the id after the pending one
        d.datum()->setPendingList(b);
        CHECK_EQ(h.liveLists(), size_t(3));
        const Value& first = d.datum()->get(a);
        CHECK(first.isList());
        CHECK_EQ(first.ptr()->id() + 1, eager.ptr()->id());
        CHECK_EQ(first.list()->size(), uint32_t(0));
        CHECK_EQ(first.ptr()->rc, uint32_t(1));
        CHECK(d.datum()->get(a).bits() == first.bits());  // the same list on a second read
        d.datum()->set(b, Value::number(3));              // overwritten unread: its id returns
        CHECK_EQ(h.liveLists(), size_t(2));
        d.datum()->setPendingList(b);
        d = Value();  // the owner dies with b unread and a made
        CHECK_EQ(h.liveLists(), size_t(1));
    }
    CHECK_EQ(h.liveLists(), size_t(0));
}

// Shared lists: equal contents are one entry however many vars name it, taking no list id; a read that may write
// swaps in a private copy, a look leaves it shared; the last user frees the entry and releases the elements.
TEST(shared_list_is_copied_on_get_and_freed_with_its_last_user) {
    Heap h;
    {
        Value n1 = h.str("a");
        ObjType t;
        uint16_t a = t.declare(n1, Value());
        Value x = h.newDatum(&t), y = h.newDatum(&t), z = h.newDatum(&t);
        Value elem = h.newList();  // something with a count of its own to watch
        Value src = h.newList();
        src.list()->append(elem);
        src.list()->append(Value::number(3));
        size_t lists = h.liveLists();
        uint32_t id = h.shareList(*src.list());
        CHECK(id != 0);
        CHECK_EQ(h.liveLists(), lists);  // takes no id
        x.datum()->setSharedList(a, id);
        uint32_t id2 = h.shareList(*src.list());
        CHECK_EQ(id2, id);  // the same contents, the same entry
        y.datum()->setSharedList(a, id2);
        CHECK_EQ(h.sharedEntries(), size_t(1));
        CHECK_EQ(x.datum()->peek(a).bits(), y.datum()->peek(a).bits());
        CHECK_EQ(h.liveLists(), lists);         // peeking made nothing
        const Value& mine = x.datum()->get(a);  // x writes: a copy of its own
        CHECK(mine.isList());
        CHECK(mine.list()->role() == List::kOverlays);
        CHECK(mine.bits() != y.datum()->peek(a).bits());
        CHECK_EQ(mine.list()->size(), uint32_t(2));
        CHECK_EQ(y.datum()->sharedIdAt(a), id);
        CHECK_EQ(h.sharedEntries(), size_t(1));
        z.datum()->setSharedList(a, h.shareList(*src.list()));
        y = Value();  // one user gone, another still holds it
        CHECK_EQ(h.sharedEntries(), size_t(1));
        z.datum()->set(a, Value());
        CHECK_EQ(h.sharedEntries(), size_t(0));  // the last one left
        CHECK_EQ(elem.ptr()->rc, uint32_t(3));   // elem, src, x's copy
    }
    CHECK_EQ(h.liveLists(), size_t(0));
}

// A bag grows 4, 8, 12; an instance of a type made in bulk goes from 4 to 10, so that the initialising of all of them
// after placement does not regrow every one and leave its old block free.
TEST(bag_growth_steps_and_bulk_types_skip_the_middle) {
    Heap h;
    {
        std::vector<Value> names;
        ObjType few, many;
        for (int i = 0; i < 12; ++i) {
            names.push_back(h.str(std::string("v") + std::to_string(i)));
            few.declare(names.back(), Value());
            many.declare(names.back(), Value());
        }
        auto fill = [&](Value& d, int n) {
            for (int i = 0; i < n; ++i) d.datum()->set(uint16_t(i), N(float(i + 1)));
        };
        Value first = h.newDatum(&few);
        fill(first, 5);
        CHECK_EQ(first.datum()->bagCapacity(), uint16_t(8));
        Value nine = h.newDatum(&few);
        fill(nine, 9);
        CHECK_EQ(nine.datum()->bagCapacity(), uint16_t(12));
        std::vector<Value> keep;
        for (int i = 0; i < 70000; ++i) keep.push_back(h.newDatum(&many));
        Value late = h.newDatum(&many);
        fill(late, 5);
        CHECK_EQ(late.datum()->bagCapacity(), uint16_t(10));
        fill(late, 10);
        CHECK_EQ(late.datum()->bagCapacity(), uint16_t(10));
        CHECK_EQ(late.datum()->get(9).num(), 10.0f);
    }
}
