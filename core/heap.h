// The object heap: id tables, the release path, and destruction. See docs/ARCHITECTURE.md, "Reference counting".
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <memory>
#include <unordered_map>
#include <vector>

#include "list.h"
#include "pool.h"
#include "string_table.h"
#include "value.h"

namespace within {

class Datum;
class ObjType;

// id -> object for one tag. Chunked so an entry never moves: a reader on another thread may index it without a lock.
class IdTable {
public:
    IdTable() = default;
    ~IdTable();
    IdTable(const IdTable&) = delete;
    IdTable& operator=(const IdTable&) = delete;

    uint32_t alloc(HeapObject* o);
    void free(uint32_t id);
    // Occupies a specific id; used for ids that come from a file.
    void place(uint32_t id, HeapObject* o);
    void reserveZero();
    // Null for an id whose list is not made yet (Datum::setPendingList): the entry then names the datum holding it.
    HeapObject* get(uint32_t id) const {
        if (id >= next_) return nullptr;
        HeapObject* o = chunks_[id >> kChunkBits][id & kChunkMask];
        return reinterpret_cast<uintptr_t>(o) & 1 ? nullptr : o;
    }
    // The datum a pending id belongs to, or null.
    Datum* pendingOwner(uint32_t id) const {
        if (id >= next_) return nullptr;
        auto p = reinterpret_cast<uintptr_t>(chunks_[id >> kChunkBits][id & kChunkMask]);
        return p & 1 ? reinterpret_cast<Datum*>(p & ~uintptr_t(1)) : nullptr;
    }
    void setPending(uint32_t id, Datum* owner) {
        chunks_[id >> kChunkBits][id & kChunkMask] =
            reinterpret_cast<HeapObject*>(reinterpret_cast<uintptr_t>(owner) | 1);
    }
    uint32_t bound() const { return next_; }  // every live id is below this
    void set(uint32_t id, HeapObject* o) { chunks_[id >> kChunkBits][id & kChunkMask] = o; }  // an id already issued
    size_t liveCount() const { return next_ - freeIds_.size() - holes_; }
    size_t bytes() const;

private:
    static constexpr uint32_t kChunkBits = 12;
    static constexpr uint32_t kChunkSize = 1u << kChunkBits;
    static constexpr uint32_t kChunkMask = kChunkSize - 1;
    static constexpr uint32_t kMaxId = 0xffffff;
    static constexpr uint32_t kNone = 0xffff;

    void ensure(uint32_t id);

    std::array<HeapObject**, ((kMaxId + 1) >> kChunkBits)> chunks_{};
    std::vector<uint32_t> freeIds_;
    uint32_t next_ = 0;
    uint32_t holes_ = 0;  // ids below next_ that are neither live nor free: NONE
};

// A visitor over one owned slot. Assigning to the Value replaces the reference.
using SlotFn = void (*)(void* ctx, Value& slot);

// What the VM must supply. All optional.
struct HeapHooks {
    void* ctx = nullptr;
    // A datum whose type sets vmHandlesZero reached a zero count; it already holds kDyingRc. Runs Del() nested and
    // synchronously, before the releasing instruction continues. Del's `..()` calls Heap::destroyDatum; returning
    // without that leaves the object alive. Every other type is torn down here without calling out.
    void (*datumZero)(void* ctx, Datum* d) = nullptr;
    // Visit every slot core cannot see: globals, world vars, every frame of every task.
    void (*visitRoots)(void* ctx, SlotFn fn, void* fnCtx) = nullptr;
    // Unlink what the VM owns before a datum goes: contents, loc, frames with this src.
    void (*datumDestroying)(void* ctx, Datum* d) = nullptr;
    // A tracked or hooked list is being changed, including by the del() sweep.
    void (*listTouched)(void* ctx, const List* l) = nullptr;
    // An atom's watched var (Datum::watchSlot, lightSlot) is about to be written, or all its vars to be dropped.
    void (*atomVarTouched)(void* ctx, Datum* d) = nullptr;
    void (*listFreed)(void* ctx, const List* l) = nullptr;
    // A frozen datum's last holder let go.
    void (*frozenGone)(void* ctx, Datum* d) = nullptr;
};

class Heap {
public:
    Heap();
    ~Heap();
    Heap(const Heap&) = delete;
    Heap& operator=(const Heap&) = delete;

    // The process's heap. Exactly one exists at a time; Value's release path finds it here.
    static Heap& get() { return *current_; }

    StringTable& strings() { return strings_; }
    HeapHooks hooks;

    Value str(std::string_view text) { return strings_.intern(text); }

    Value newList(uint32_t reserve = 0);
    // Tag says which id table. A tag whose objects are bigger than Datum (the VM's atoms) registers
    // that size once, first; the extra bytes start zeroed.
    void registerDatumKind(Tag tag, size_t size);
    Value newDatum(ObjType* type, Tag tag = Tag::Datum);

    IdTable& table(Tag t);
    // id -> live object, the lookup behind locate("[0x...]"). Null once destroyed.
    HeapObject* byId(Tag t, uint32_t id);

    void destroyDatum(Datum* d, uint32_t holds = 0);

    // Nulls every slot holding target until its count is `until`, stopping there. Any other value a
    // visited slot dropped dies after the walk, so no DM code runs during it.
    void sweepReferences(HeapObject* target, uint32_t until);
    uint64_t sweeps() const { return sweeps_; }
    uint64_t tableWalks() const {
        return tableWalks_;
    }  // sweeps whose holder was not in the roots or the target itself
    uint64_t sweepEntries() const { return sweepEntries_; }  // ids the table walks looked at, hints included
    double sweepSeconds() const { return double(sweepNanos_) * 1e-9; }

    // Releases owned bits last-to-first: slots[n-1] goes first. Re-entrant under a Del() hook.
    void releaseBackToFront(const uint64_t* slots, size_t n);
    // Queues a release for the end of the enclosing walk.
    void deferRelease(Value v) { pending_.push_back(v.releaseBits()); }

    // Bytes the object pools hold from malloc (in use or free), and the block size of each.
    size_t listPoolBytes() const { return listPool_.chunkBytes(); }
    size_t datumPoolBytes(Tag t) const { return datumPools_[idx(t)] ? datumPools_[idx(t)]->chunkBytes() : 0; }
    size_t datumBlockSize(Tag t) const { return datumSizes_[idx(t)]; }
    bool hasTable(Tag t) const { return tables_[idx(t)] != nullptr; }
    size_t stringIdBytes() const { return stringIds_.bytes(); }

    // Lists made on first read (Datum::setPendingList): the id is issued first, the object later.
    // What a view list stands for: owned bits, kept off the list itself.
    void setViewOwner(const List* l, uint64_t bits) { viewOwners_[l] = bits; }
    uint64_t viewOwnerBits(const List* l) const {
        auto it = viewOwners_.find(l);
        return it == viewOwners_.end() ? 0 : it->second;
    }
    uint64_t takeViewOwner(const List* l) {
        auto it = viewOwners_.find(l);
        if (it == viewOwners_.end()) return 0;
        uint64_t bits = it->second;
        viewOwners_.erase(it);
        return bits;
    }
    uint32_t reserveListId(Datum* owner) {
        IdTable& t = table(Tag::List);
        uint32_t id = t.alloc(nullptr);
        t.setPending(id, owner);
        return id;
    }
    // Turns the empty, otherwise unreferenced lists that datum vars hold into pending ones, and trims the spare
    // room in every list. Run once the world is built, when no raw list pointer is in flight.
    struct CompactStats {
        size_t pending = 0, trimmedBytes = 0;
    };
    CompactStats compactLists();
    // The pending half of it, for datums just built: the freed list blocks are reused by the ones built next,
    // so a world of millions of atoms never holds millions of empty lists at once.
    void compactDatum(Datum* d, CompactStats& st);
    void trimLists(CompactStats& st);
    // The list behind a pending id, made now; null if the id holds nothing.
    List* materializeListId(uint32_t id);
    void releasePendingListId(uint32_t id) { table(Tag::List).free(id); }
    Value listAt(uint32_t id);

    // Immutable lists several vars hold at once. An entry is a detached list (id 0, in no id table, so it takes no
    // \ref) counted by its users: each slot naming it (Datum::setSharedList). Equal contents share one entry. The last
    // unshare frees it. shareList returns an id with one use counted for the caller, or 0 when src should not be shared
    // (empty or associative); shareRef counts another use of an id already held.
    uint32_t shareList(const List& src);
    void shareRef(uint32_t id) { ++shared_[id].users; }
    void unshare(uint32_t id);
    const Value& sharedValue(uint32_t id) const { return shared_[id].list; }
    // A private, ordinary copy of the entry, with the role of an overlays list.
    Value copyShared(uint32_t id);
    size_t sharedEntries() const { return shared_.size() - sharedFree_.size() - 1; }
    // Every live entry's list, for the del() sweep.
    template <class F>
    void eachShared(F&& f) {
        for (uint32_t i = 1; i < shared_.size(); ++i)
            if (shared_[i].list.isList()) f(shared_[i].list.list());
    }

    size_t liveLists() const { return tables_[idx(Tag::List)]->liveCount(); }
    size_t liveDatums() const { return liveDatums_; }  // not yet destroyed
    size_t heldDatums() const { return heldDatums_; }  // not yet freed: live, plus destroyed and still referenced

    void onZero(HeapObject* o);  // detail::onZero lands here

    // The watched datums and lists (Datum::watch, List::watch) that changed or were freed since the last
    // drain, each once per watch. Whoever built something from them drains this before trusting it. An
    // entry may name an object already freed: it is an address, never dereferenced.
    std::vector<const HeapObject*>& watchLog() { return watchLog_; }
    void noteWatched(const HeapObject* o) { watchLog_.push_back(o); }
    // The animated datums (Datum::markAnimated) deleted or freed since the last drain; addresses, as above.
    std::vector<const HeapObject*>& animatedGone() { return animatedGone_; }

private:
    static constexpr size_t idx(Tag t) { return static_cast<size_t>(t); }
    void dispatchZero(HeapObject* o);
    void drain(size_t base);
    void freeList(List* l);
    void freeDatum(Datum* d);
    void teardown(Datum* d, uint32_t holds);
    static bool holds(const HeapObject* o, uint64_t bits);
    void holdersAmong(size_t k, uint32_t from, uint32_t n, bool down, uint64_t bits, std::vector<uint32_t>& out) const;
    Pool& datumPool(Tag t);

    static Heap* current_;

    IdTable stringIds_;
    StringTable strings_;
    std::array<std::unique_ptr<IdTable>, 128> tables_;
    std::array<std::unique_ptr<Pool>, 128> datumPools_;
    std::array<size_t, 128> datumSizes_{};
    Pool listPool_;
    struct SharedEntry {
        Value list;
        uint64_t hash = 0;
        uint32_t users = 0;
    };
    std::deque<SharedEntry> shared_ = std::deque<SharedEntry>(1);  // slot 0 is no entry
    std::vector<uint32_t> sharedFree_;
    std::unordered_multimap<uint64_t, uint32_t> sharedByHash_;
    std::vector<uint64_t> pending_;                         // owned bits waiting to be released; LIFO
    std::unordered_map<const List*, uint64_t> viewOwners_;  // owned bits: what each view list stands for
    std::vector<const HeapObject*> watchLog_, animatedGone_;
    size_t liveDatums_ = 0;
    size_t heldDatums_ = 0;
    static constexpr size_t kSweepHints = 16;
    std::array<uint64_t, kSweepHints> sweepHints_ = [] {
        std::array<uint64_t, kSweepHints> a;
        a.fill(~0ULL);
        return a;
    }();
    size_t sweepHintPos_ = 0;
    uint64_t sweeps_ = 0, tableWalks_ = 0, sweepEntries_ = 0, sweepNanos_ = 0;
};

}  // namespace within
