#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

namespace within::vm::dmre {

inline constexpr int kMaxGroups = 9;

struct Span {
    int32_t s = -1, e = -1;
    bool empty() const { return s < 0 || e <= s; }
};

struct Match {
    int32_t start = 0, end = 0;
    Span g[kMaxGroups + 1];  // g[1..ngroup]
};

// Steps a search may still take. Shared by every Find of one DM-level operation.
struct Budget {
    int64_t left;
    static Budget forText(size_t textLen) { return {kBase + kPerByte * static_cast<int64_t>(textLen)}; }
    static constexpr int64_t kBase = 32'000'000, kPerByte = 64;
};

enum class Found { No, Yes, OutOfBudget };

class Regex {
public:
    static std::shared_ptr<Regex> compile(std::string_view pattern, std::string_view flags, std::string& err);
    ~Regex();

    // The leftmost match starting in [from, lastStart] (byte offsets). A match beginning exactly at lastStart must be
    // empty; it may run past lastStart otherwise.
    Found find(std::string_view s, int from, int lastStart, Budget& budget, Match& out) const;

    int ngroup() const { return ngroup_; }
    bool global() const { return global_; }

    struct Prog;

private:
    Regex();
    std::unique_ptr<Prog> prog_;
    int ngroup_ = 0;
    bool global_ = false;
};

}  // namespace within::vm::dmre
