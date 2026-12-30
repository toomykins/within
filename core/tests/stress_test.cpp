// Random object graphs against a shadow count, to run under ASan/UBSan. Nothing here asserts DM
// semantics; it asserts the counts, that nothing is touched after it is freed, and that dropping
// everything leaves nothing behind.
#include <map>
#include <random>
#include <string>
#include <vector>

#include "core/datum.h"
#include "core/heap.h"
#include "test.h"

using namespace within;

namespace {

struct Stress {
    Heap heap;
    std::mt19937 rng;
    std::vector<Value> roots;
    size_t dels = 0;

    explicit Stress(uint32_t seed) : rng(seed), roots(256) {
        heap.hooks.ctx = this;
        heap.hooks.datumZero = [](void* c, Datum* d) {
            auto* s = static_cast<Stress*>(c);
            ++s->dels;
            // A Del() that does real work: makes garbage, reads a root, sometimes drops one.
            Value tmp = s->heap.newList();
            tmp.list()->append(s->heap.str("del-" + std::to_string(s->rng() % 50)));
            if (s->rng() % 8 == 0) s->roots[s->rng() % s->roots.size()] = Value();
            s->heap.destroyDatum(d);
        };
        heap.hooks.visitRoots = [](void* c, SlotFn fn, void* ctx) {
            for (Value& r : static_cast<Stress*>(c)->roots) fn(ctx, r);
        };
    }
    uint32_t r(uint32_t n) { return static_cast<uint32_t>(rng() % n); }
    Value& root() { return roots[r(uint32_t(roots.size()))]; }

    Value any(ObjType* t) {
        switch (r(5)) {
            case 0: return Value::number(float(r(100)));
            case 1: return heap.str("s" + std::to_string(r(500)));
            case 2: return heap.newList();
            case 3: return heap.newDatum(t);
            default: return root();
        }
    }

    void step(ObjType* t, uint16_t slots) {
        Value target = root();
        Value v = any(t);
        if (target.isList()) {
            List* l = target.list();
            switch (r(9)) {
                case 0:
                case 1:
                case 2: l->append(v); break;
                case 3:
                    if (l->size()) l->set(r(l->size()), v);
                    break;
                case 4:
                    if (l->size()) l->removeAt(r(l->size()));
                    break;
                case 5:
                    if (l->size()) {
                        uint32_t a = r(l->size());
                        l->cut(a, a + r(8));
                    }
                    break;
                case 6: l->insert(r(l->size() + 1), v); break;
                case 7: l->assocSet(heap.str("k" + std::to_string(r(16))), v); break;
                default: l->assocSet(v, heap.str("v")); break;
            }
        } else if (target.tag() == Tag::Datum && !target.datum()->deleted()) {
            if (r(40) == 0) {
                heap.destroyDatum(target.datum(), 1);
            } else {
                target.datum()->set(uint16_t(r(slots)), v);
            }
        } else {
            root() = v;
        }
    }

    // Recomputes every list and datum's stored count from the slots and checks the header agrees
    // with no more than that plus the roots: a lost decref shows as a higher header count.
    void audit() {
        std::map<HeapObject*, uint32_t> seen;
        auto note = [&](const Value& v) {
            if (v.isHeap()) ++seen[v.ptr()];
        };
        for (const Value& v : roots) note(v);
        struct C {
            decltype(note)* f;
        } ctx{&note};
        auto cb = [](void* c, Value& v) { (*static_cast<C*>(c)->f)(v); };
        IdTable& lists = heap.table(Tag::List);
        for (uint32_t i = 0; i < lists.bound(); ++i)
            if (auto* l = static_cast<List*>(lists.get(i))) l->eachSlot(cb, &ctx);
        IdTable& ds = heap.table(Tag::Datum);
        for (uint32_t i = 0; i < ds.bound(); ++i)
            if (auto* d = static_cast<Datum*>(ds.get(i))) d->eachSlot(cb, &ctx);
        for (auto& [o, n] : seen) {
            if (o->tag() == Tag::String) continue;
            CHECK_EQ(o->rc, n);
        }
    }
};

}  // namespace

static void runSeed(uint32_t seed, int steps) {
    Stress s(seed);
    {
        ObjType t;
        t.vmHandlesZero = true;
        std::vector<Value> names;
        for (int i = 0; i < 12; ++i) {
            names.push_back(s.heap.str("var" + std::to_string(i)));
            t.declare(names.back(), Value());
        }
        s.roots[0] = s.heap.newList();
        s.roots[1] = s.heap.newDatum(&t);
        for (int i = 0; i < steps; ++i) {
            s.step(&t, 12);
            if (i % 20000 == 0) s.audit();
        }
        s.audit();

        // Drop all roots, then del whatever cycles kept alive: every object must go.
        for (Value& r : s.roots) r = Value();
        IdTable& ds = s.heap.table(Tag::Datum);
        for (uint32_t i = 0; i < ds.bound(); ++i) {
            if (auto* o = ds.get(i)) {
                Value hold = Value::of(o);
                s.heap.destroyDatum(hold.datum(), 1);
            }
        }
        // What is left is lists in cycles with each other; the Heap reclaims them at exit.
        CHECK_EQ(s.heap.liveDatums(), size_t(0));
        CHECK_EQ(s.heap.heldDatums(), size_t(0));
    }
    CHECK(s.dels > 0);
}

TEST(random_graphs) {
    for (uint32_t seed = 1; seed <= 6; ++seed) runSeed(seed, 300000);
}

TEST_MAIN
