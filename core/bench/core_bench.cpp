// Hot paths of the value, list, string and datum code.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "core/datum.h"
#include "core/heap.h"

using namespace within;

namespace {

volatile uint64_t gSink;

template <class F>
void bench(const char* name, double opsPerIter, F&& f) {
    double best = 1e30;
    for (int round = 0; round < 5; ++round) {
        size_t iters = 1;
        for (;;) {
            auto t0 = std::chrono::steady_clock::now();
            f(iters);
            double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (s > 0.05) {
                best = std::min(best, s * 1e9 / double(iters));
                break;
            }
            iters *= 4;
        }
    }
    std::printf("%-38s %10.2f ns/iter %8.2f ns/op\n", name, best, best / opsPerIter);
}

}  // namespace

int main() {
    Heap h;
    {
        Value num = Value::number(3.5f);
        Value str = h.str("a moderately long interned-ish string value");
        Value list = h.newList();
        std::vector<Value> slots(1024);

        bench("value copy, number", 1, [&](size_t n) {
            for (size_t i = 0; i < n; ++i) {
                slots[i & 1023] = num;
                std::atomic_signal_fence(std::memory_order_seq_cst);
            }
        });
        bench("value copy, ref (inc+dec)", 1, [&](size_t n) {
            for (size_t i = 0; i < n; ++i) {
                slots[i & 1023] = list;
                std::atomic_signal_fence(std::memory_order_seq_cst);
            }
        });

        // 96 pushes, 96 pops. Popping a real stack releases.
        ObjType t;
        Value obj = h.newDatum(&t);
        std::vector<Value> stack(96);
        bench("stack push/pop 96 mixed", 192, [&](size_t n) {
            for (size_t i = 0; i < n; ++i) {
                size_t sp = 0;
                for (int j = 0; j < 32; ++j) {
                    stack[sp++] = num;
                    stack[sp++] = str;
                    stack[sp++] = obj;
                }
                while (sp) { stack[--sp] = Value(); }
                std::atomic_signal_fence(std::memory_order_seq_cst);
            }
        });

        // 1024 appends over mixed kinds into a fresh list.
        std::vector<Value> strs;
        for (int i = 0; i < 64; ++i) strs.push_back(h.str("elem-" + std::to_string(i)));
        bench("list build 1024 mixed", 1024, [&](size_t n) {
            for (size_t i = 0; i < n; ++i) {
                Value l = h.newList();
                List* p = l.list();
                for (int j = 0; j < 1024; ++j) {
                    switch (j % 4) {
                        case 0: p->append(Value::number(float(j))); break;
                        case 1: p->append(strs[size_t(j) % 64]); break;
                        case 2: p->append(obj); break;
                        default: p->append(Value());
                    }
                }
            }
        });

        bench("list create+free, empty", 1, [&](size_t n) {
            for (size_t i = 0; i < n; ++i) Value l = h.newList();
        });

        bench("list create 3-element, free", 1, [&](size_t n) {
            for (size_t i = 0; i < n; ++i) {
                Value l = h.newList();
                l.list()->append(num);
                l.list()->append(str);
                l.list()->append(obj);
            }
        });

        // String compare: equal text, the case a `==` chain mostly hits.
        std::string longA(200, 'x');
        Value s1 = h.str(longA);
        Value s2 = h.str(longA);
        Value s3 = h.str(longA + "y");
        bench("string ==, equal, 200 bytes", 1, [&](size_t n) {
            uint64_t c = 0;
            for (size_t i = 0; i < n; ++i) {
                c += s1.identical(s2);
                c += s1.identical(s3);
                std::atomic_signal_fence(std::memory_order_seq_cst);
            }
            gSink = c;
        });
        bench("std::string ==, equal, 200 bytes", 1, [&](size_t n) {
            std::string a(200, 'x'), b(200, 'x');
            uint64_t c = 0;
            for (size_t i = 0; i < n; ++i) {
                c += (a == b);
                std::atomic_signal_fence(std::memory_order_seq_cst);
            }
            gSink = c;
        });

        std::vector<std::string> texts;
        for (int i = 0; i < 4096; ++i) texts.push_back("obj/item/weapon/thing_" + std::to_string(i));
        std::vector<Value> held;
        for (const std::string& s : texts) held.push_back(h.str(s));
        bench("intern, hit (32 bytes)", 1, [&](size_t n) {
            for (size_t i = 0; i < n; ++i) Value v = h.str(texts[i & 4095]);
        });
        size_t counter = 0;
        bench("intern miss + free (32 bytes)", 1, [&](size_t n) {
            char buf[40];
            for (size_t i = 0; i < n; ++i) {
                int len = std::snprintf(buf, sizeof buf, "fresh/string/number/%012zu", counter++);
                Value v = h.str({buf, size_t(len)});
            }
        });

        // 5 writes then 5 reads, on one object.
        ObjType vt;
        std::vector<Value> names;
        for (const char* nm : {"name", "icon_state", "dir", "layer", "pixel_x"}) {
            names.push_back(h.str(nm));
            vt.declare(names.back(), Value());
        }
        Value d = h.newDatum(&vt);
        bench("var r/w 5+5 by slot", 10, [&](size_t n) {
            float acc = 0;
            for (size_t i = 0; i < n; ++i) {
                for (uint16_t k = 0; k < 5; ++k) d.datum()->set(k, Value::number(float(k) + float(i)));
                for (uint16_t k = 0; k < 5; ++k) acc += d.datum()->get(k).num();
            }
            gSink = uint64_t(acc);
        });
        bench("var r/w 5+5 by name", 10, [&](size_t n) {
            float acc = 0;
            for (size_t i = 0; i < n; ++i) {
                for (uint16_t k = 0; k < 5; ++k)
                    d.datum()->set(vt.slotOf(names[k].str()), Value::number(float(k) + float(i)));
                for (uint16_t k = 0; k < 5; ++k) acc += d.datum()->get(vt.slotOf(names[k].str())).num();
            }
            gSink = uint64_t(acc);
        });

        bench("datum create+destroy", 1, [&](size_t n) {
            for (size_t i = 0; i < n; ++i) Value v = h.newDatum(&vt);
        });

        // Memory shape: a station's worth of atoms' worth of datums with few written vars.
        std::printf("sizeof Value %zu, List %zu, Datum %zu, DmString header %zu\n", sizeof(Value), sizeof(List),
                    sizeof(Datum), sizeof(DmString));
        for (Value& v : slots) v = Value();
        (void)gSink;
    }
    return 0;
}
