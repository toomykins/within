// Lists of what a client holds, looked up by the object each entry is about.
#pragma once
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace within::game {

// A pointer to a size_t, open addressing: the first insert of a key wins.
class PtrIndex {
public:
    explicit PtrIndex(size_t n) { reset(n); }
    void reset(size_t n) {
        size_t cap = 16;
        while (cap < n * 2) cap <<= 1;
        keys_.assign(cap, nullptr);
        vals_.resize(cap);
        mask_ = cap - 1;
        used_ = 0;
    }
    void insert(const void* k, size_t v) {
        size_t i = slot(k);
        if (!keys_[i]) keys_[i] = k, vals_[i] = v, used_++;
    }
    const size_t* find(const void* k) const {
        size_t i = slot(k);
        return keys_[i] ? &vals_[i] : nullptr;
    }
    bool full() const { return (used_ + 1) * 4 > keys_.size() * 3; }

private:
    size_t slot(const void* k) const {
        size_t i = (reinterpret_cast<uintptr_t>(k) >> 4) * 0x9e3779b97f4a7c15ull >> 20 & mask_;
        while (keys_[i] && keys_[i] != k) i = (i + 1) & mask_;
        return i;
    }
    std::vector<const void*> keys_;
    std::vector<size_t> vals_;
    size_t mask_ = 0, used_ = 0;
};

// A vector whose entries are found by `keyOf(entry)` without a scan. The index is built at the first lookup after a
// change of membership; short lists are scanned.
template <typename T>
class Keyed {
public:
    using iterator = typename std::vector<T>::iterator;
    using const_iterator = typename std::vector<T>::const_iterator;
    Keyed() = default;
    Keyed& operator=(std::vector<T> v) {
        items_ = std::move(v);
        indexed_ = false;
        return *this;
    }
    size_t size() const { return items_.size(); }
    bool empty() const { return items_.empty(); }
    iterator begin() { return items_.begin(); }
    iterator end() { return items_.end(); }
    const_iterator begin() const { return items_.begin(); }
    const_iterator end() const { return items_.end(); }
    // Entries may be moved down over dropped ones through this, as long as an erase of the rest follows.
    T& operator[](size_t i) { return items_[i]; }
    const T& operator[](size_t i) const { return items_[i]; }
    T& back() { return items_.back(); }
    void push_back(T v) {
        items_.push_back(std::move(v));
        if (!indexed_) return;
        if (index_.full())
            indexed_ = false;
        else if (const void* k = keyOf(items_.back()))
            index_.insert(k, items_.size() - 1);
    }
    void erase(const_iterator from, const_iterator to) {
        items_.erase(from, to);
        indexed_ = false;
    }
    void erase(const_iterator at) {
        items_.erase(at);
        indexed_ = false;
    }
    void clear() {
        items_.clear();
        indexed_ = false;
    }
    // The first entry about `key` that `same` accepts.
    template <typename Same>
    T* find(const void* key, Same same) {
        if (!key || items_.empty()) return nullptr;
        if (items_.size() > kScan) {
            if (!indexed_) build();
            const size_t* at = index_.find(key);
            if (!at) return nullptr;
            if (*at < items_.size() && keyOf(items_[*at]) == key && same(items_[*at])) return &items_[*at];
        }
        for (T& e : items_)
            if (keyOf(e) == key && same(e)) return &e;
        return nullptr;
    }

private:
    static constexpr size_t kScan = 6;
    void build() {
        index_.reset(items_.size() + 8);
        for (size_t i = 0; i < items_.size(); i++)
            if (const void* k = keyOf(items_[i])) index_.insert(k, i);
        indexed_ = true;
    }
    std::vector<T> items_;
    PtrIndex index_{0};
    bool indexed_ = false;
};

}  // namespace within::game
