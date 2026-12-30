// A list's association table: dense entries in insertion order, plus an index once it is too big to
// scan. Once it exists it holds every distinct element, so it is also the list's membership index.
#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>

namespace within {

class AssocTable {
public:
    struct Entry {
        uint64_t key;    // borrowed: the element owns it
        uint64_t val;    // owned, or all-ones when the key has no association
        uint32_t count;  // copies of this key in the list; 0 marks a dead entry
    };

    AssocTable() = default;
    ~AssocTable();
    AssocTable(const AssocTable&) = delete;
    AssocTable& operator=(const AssocTable&) = delete;

    int64_t find(uint64_t key) const;
    Entry& at(int64_t e) { return entries_[e]; }
    const Entry& at(int64_t e) const { return entries_[e]; }
    Entry& add(uint64_t key);
    void erase(int64_t e);

    uint32_t used() const { return used_; }  // entry slots, dead ones included
    uint32_t live() const { return live_; }
    uint32_t valued() const { return valued_; }  // keys that have an association
    uint64_t swapVal(Entry& en, uint64_t val) {
        valued_ += (val != kAbsent) - (en.val != kAbsent);
        return std::exchange(en.val, val);
    }
    size_t bytes() const;  // malloc'd storage, headers included

    static constexpr uint64_t kAbsent = ~0ULL;

private:
    static constexpr uint32_t kLinearMax = 8;
    static constexpr uint32_t kEmpty = 0xffffffff;
    static constexpr uint32_t kDeleted = 0xfffffffe;

    void rebuild(uint32_t minEntries);
    void link(uint32_t e);

    Entry* entries_ = nullptr;
    uint32_t* index_ = nullptr;
    uint32_t used_ = 0;
    uint32_t live_ = 0;
    uint32_t valued_ = 0;
    uint32_t cap_ = 0;
    uint32_t indexMask_ = 0;
};

}  // namespace within
