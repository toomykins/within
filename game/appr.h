// The appearance-id allocator. A client caches appearances by id, so an id is
// never redefined within a stream: a changed appearance takes a fresh id, and the same content always resolves
// to the same one. An id is held by each connected client that was sent it; when the last holder disconnects
// the id is freed, and the next distinct appearance takes the most recently freed one first.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace within::game {

class ApprAlloc {
public:
    using Bytes = std::vector<uint8_t>;

    // The id for an appearance value (a 0x26 body without its leading id), minted on first sight.
    uint32_t alloc(const Bytes& content) {
        auto [it, fresh] = byVal_.try_emplace(content, 0);
        if (!fresh) return it->second;
        uint32_t id;
        if (!free_.empty()) {
            id = free_.back();
            free_.pop_back();
        } else {
            id = next_++;
        }
        it->second = id;
        at(id).content = &it->first;
        at(id).minted = true;
        return id;
    }
    bool wasSent(const std::string& ckey, uint32_t id) const {
        const Held* h = heldBy(ckey);
        return h && h->has(id);
    }
    // Records that ckey's client holds the id; the first time takes one reference. True when it did not.
    bool markSent(const std::string& ckey, uint32_t id) {
        const Held* known = heldBy(ckey);
        Held& h = known ? const_cast<Held&>(*known) : sent_[ckey];
        if (h.has(id)) return false;
        h.set(id);
        Id& e = at(id);
        if (!e.pinned) e.refs++;
        return true;
    }
    // The first id from `id` on that a login burst may give a meaning of its own: every burst numbers what it defines
    // from 0, and an id alloc() gave out stands for one look with every client.
    uint32_t nextBurst(uint32_t id) const {
        while (id < ids_.size() && ids_[id].minted) id++;
        return id;
    }
    // Ids the burst bakes in never free, and the dynamic space starts above them.
    void pin(uint32_t id) { at(id).pinned = true; }
    void raiseFloor(uint32_t id) {
        if (id + 1 > next_) next_ = id + 1;
    }
    // The client freed this id (c2s 0x0073): it no longer holds the definition, so the next bind must send it again. The
    // id and its content stay assigned (a late poll is still answered), only the "client holds it" mark goes.
    void markFreed(const std::string& ckey, uint32_t id) {
        const Held* h = heldBy(ckey);
        if (!h || !h->has(id)) return;
        const_cast<Held*>(h)->clear(id);
        Id& e = at(id);
        if (e.refs > 0) e.refs--;
    }
    // Drops every reference the client held; an id nobody holds any more is freed for reuse.
    void releaseClient(const std::string& ckey) {
        auto it = sent_.find(ckey);
        if (it == sent_.end()) return;
        for (uint32_t id = 0; id < it->second.bits.size() * 64; id++) {
            if (!it->second.has(id)) continue;
            Id& e = at(id);
            if (e.pinned || --e.refs > 0) continue;
            if (e.content) {
                auto v = byVal_.find(*e.content);
                e.content = nullptr;
                if (v != byVal_.end() && v->second == id) byVal_.erase(v);
            }
            e.refs = 0;
            free_.push_back(id);
            freed_++;
        }
        lastKey_ = nullptr;
        sent_.erase(it);
    }
    // How many ids were ever freed: an id noted at an earlier count may stand for something else now.
    uint64_t freed() const { return freed_; }
    const Bytes* contentOf(uint32_t id) const { return id < ids_.size() ? ids_[id].content : nullptr; }
    uint32_t next() const { return next_; }
    uint32_t take() { return next_++; }  // a fresh id outside the content map (an identity's own id)

private:
    struct Id {
        const Bytes* content = nullptr;
        int refs = 0;
        bool pinned = false, minted = false;
    };
    // The ids one client holds.
    struct Held {
        std::vector<uint64_t> bits;
        bool has(uint32_t id) const { return id / 64 < bits.size() && (bits[id / 64] >> (id % 64) & 1); }
        void set(uint32_t id) {
            if (id / 64 >= bits.size()) bits.resize(id / 64 + 1 + bits.size() / 2);
            bits[id / 64] |= uint64_t(1) << (id % 64);
        }
        void clear(uint32_t id) { bits[id / 64] &= ~(uint64_t(1) << (id % 64)); }
    };
    struct ContentHash {
        size_t operator()(const Bytes& b) const {
            return std::hash<std::string_view>()({reinterpret_cast<const char*>(b.data()), b.size()});
        }
    };
    Id& at(uint32_t id) {
        if (id >= ids_.size()) ids_.resize(size_t(id) + 1 + ids_.size() / 2);
        return ids_[id];
    }
    // Calls about one client come in runs.
    const Held* heldBy(const std::string& ckey) const {
        if (lastKey_ && *lastKey_ == ckey) return last_;
        auto it = sent_.find(ckey);
        if (it == sent_.end()) return nullptr;
        lastKey_ = &it->first, last_ = &it->second;
        return last_;
    }
    uint32_t next_ = 0;
    uint64_t freed_ = 0;
    std::unordered_map<Bytes, uint32_t, ContentHash> byVal_;
    std::vector<Id> ids_;
    std::vector<uint32_t> free_;
    std::map<std::string, Held> sent_;
    mutable const std::string* lastKey_ = nullptr;
    mutable const Held* last_ = nullptr;
};

}  // namespace within::game
