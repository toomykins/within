// Minimal test harness: no third-party dependency in the engine, tests included.
#pragma once

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace wt {

struct Case {
    const char* name;
    void (*fn)();
};

inline std::vector<Case>& cases() {
    static std::vector<Case> c;
    return c;
}

inline int& failures() {
    static int f = 0;
    return f;
}

inline std::string show(const std::string& s) { return s; }
template <class T>
std::string show(const T& v) {
    return std::to_string(v);
}

struct Reg {
    Reg(const char* n, void (*f)()) { cases().push_back({n, f}); }
};

inline int run() {
    int failed = 0;
    for (const Case& c : cases()) {
        int before = failures();
        c.fn();
        bool ok = failures() == before;
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", c.name);
        failed += !ok;
    }
    std::printf("%zu cases, %d failed\n", cases().size(), failed);
    return failed ? 1 : 0;
}

}  // namespace wt

#define TEST(name)                                 \
    static void test_##name();                     \
    static wt::Reg reg_##name(#name, test_##name); \
    static void test_##name()

#define CHECK(cond)                                                         \
    do {                                                                    \
        if (!(cond)) {                                                      \
            std::printf("  %s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
            ++wt::failures();                                               \
        }                                                                   \
    } while (0)

#define CHECK_EQ(a, b)                                                                                     \
    do {                                                                                                   \
        auto va = (a);                                                                                     \
        auto vb = (b);                                                                                     \
        if (!(va == vb)) {                                                                                 \
            std::printf("  %s:%d: %s == %s: %s vs %s\n", __FILE__, __LINE__, #a, #b, wt::show(va).c_str(), \
                        wt::show(vb).c_str());                                                             \
            ++wt::failures();                                                                              \
        }                                                                                                  \
    } while (0)

#define TEST_MAIN \
    int main() { return wt::run(); }
