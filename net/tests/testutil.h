// Tiny test harness shared by the within/net and within/proto tests (header only, no dependency).
#pragma once
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace tu {

inline int& failures() {
    static int n = 0;
    return n;
}
inline int& checks() {
    static int n = 0;
    return n;
}

#define CHECK(cond)                                                                                        \
    do {                                                                                                   \
        tu::checks()++;                                                                                    \
        if (!(cond)) {                                                                                     \
            tu::failures()++;                                                                              \
            if (tu::failures() <= 25) std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                                                  \
    } while (0)

#define CHECK_MSG(cond, msg)                                                                                         \
    do {                                                                                                             \
        tu::checks()++;                                                                                              \
        if (!(cond)) {                                                                                               \
            tu::failures()++;                                                                                        \
            if (tu::failures() <= 25)                                                                                \
                std::fprintf(stderr, "FAIL %s:%d: %s -- %s\n", __FILE__, __LINE__, #cond, std::string(msg).c_str()); \
        }                                                                                                            \
    } while (0)

inline std::vector<std::string> split(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream is(s);
    std::string t;
    while (is >> t) out.push_back(t);
    return out;
}

// An input that is not there is a failure.
inline int missing(const std::string& what) {
    std::fprintf(stderr, "FAIL: required input missing: %s\n", what.c_str());
    return 1;
}

inline int finish(const char* name) {
    std::printf("%s: %d checks, %d failures\n", name, checks(), failures());
    return failures() ? 1 : 0;
}

}  // namespace tu
