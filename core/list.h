// A DM list: ordered elements plus an optional association table.
#pragma once

#include <utility>

#include <cstdint>

#include "assoc.h"
#include "value.h"

namespace within {

class Datum;

class List : public HeapObject {
public:
    // Indexes here are 0-based; the VM maps DM's 1-based forms. The elements span is invalidated by
    // any call that can run DM code or grow the list.
    uint32_t size() const { return len_; }
    const Value& at(uint32_t i) const { return data()[i]; }
    const Value* begin() const { return data(); }
    const Value* end() const { return data() + len_; }

    void reserve(uint32_t n);
    void append(Value v) {
        touched();
        if (head_ + len_ == cap_) [[unlikely]]
            grow(len_ + 1);
        if (assoc_) [[unlikely]]
            assocAdded(v);
        mem_[head_ + len_++] = v.releaseBits();
    }
    void insert(uint32_t i, Value v);
    void set(uint32_t i, Value v);
    // Exchanges two positions; associations stay with their keys.
    void swap(uint32_t i, uint32_t j) {
        touched();
        std::swap(mem_[head_ + i], mem_[head_ + j]);
    }
    bool removeAt(uint32_t i);
    // DM `L -= v`: the LAST occurrence.
    bool removeLast(const Value& v);
    // [from,to).
    uint32_t cut(uint32_t from, uint32_t to);
    void resize(uint32_t n);  // growth pads with null

    // First index of v, or -1. Bits compare: strings are interned, refs are identity.
    int64_t indexOf(const Value& v) const;
    int64_t lastIndexOf(const Value& v) const;

    // L[key]. Null when unset. `set` appends the key as an element if it is not one yet; the key's reference is the
    // element's, the table owns only the value (refcount: a key counts once). Removing or replacing ANY copy of a key
    // drops its association and releases the value at once, even when another copy remains.
    Value assocGet(const Value& key) const;
    void assocSet(const Value& key, Value value);
    // True only for a key given a value, even a null one: json_encode tells list("a") from a["a"]=null.
    bool assocHas(const Value& key) const;
    bool hasAssoc() const {
        return assoc_ && assoc_->valued();
    }  // some key has one: a list that lost its last association is a plain list again

    // Visits every slot this list owns, for the del() sweep: elements and association values. A
    // changed element keeps its position, and its old key's association goes, as for set(). The sweep
    // calls touched() if any reference was cleared, before running deferred releases.
    void eachSlot(void (*fn)(void* ctx, Value& slot), void* ctx);

    uint32_t capacity() const { return cap_; }
    // Malloc'd bytes behind the header, usable size plus chunk overhead: the element array, and the table.
    size_t elementBytes() const;
    size_t assocBytes() const;

    // A tracked list tells the heap's listTouched hook about changes, so an index built over tracked lists
    // knows which of them went stale (the VM tracks vis_contents, to answer vis_locs). A hooked list (a turf's
    // contents) tells the same hook, which the VM tells apart by hooked().
    void track() { flags_ |= kTracked; }
    bool tracked() const { return flags_ & kTracked; }
    void hook() { flags_ |= kHooked, ++hooks; }
    static inline uint64_t hooks = 0;  // how many lists were given the hook
    bool hooked() const { return flags_ & kHooked; }
    void touched() {
        if (flags_ & (kTracked | kHooked | kWatched)) [[unlikely]]
            touchedMarked();
    }
    // As Datum::watch: the next change, or the list's free, is reported once to Heap::watchLog.
    void watch() { flags_ |= kWatched; }
    bool watched() const { return flags_ & kWatched; }
    void noteChanged() {
        if (flags_ & kWatched) [[unlikely]]
            reportChanged();
    }

    // A list that stands for something else, kept alive with its owner: a datum's `vars` (stores are carried
    // back to the datum) or an area's `contents` (Add moves the thing in).
    enum Role : uint8_t {
        kPlain = 0,
        kVars = 1,
        kAreaContents = 2,
        kOverlays = 3,
        kFilters = 4,
        kAlist = 5,
        kUnique = 6,
        kColorMatrix = 7,  // a colour in the form an atom keeps it: 20 numbers, its alpha among them
        kArgs = 8,         // a running proc's `args`: each entry is the argument itself, and there are as many
        kContents = 9,     // the contents of an obj, mob or turf, or of the world: whose it is, its entries tell
        kVerbs = 10,       // proc paths in order, each once
        kGroup = 11        // a mob's group: mobs, each once
    };
    Role role() const { return static_cast<Role>(role_); }
    // A view with as many entries as what it shows: they can be written, but none added or taken away.
    bool fixedView() const { return role_ == kVars || role_ == kArgs; }
    bool contentsView() const { return role_ == kContents || role_ == kAreaContents; }
    // The owner is kept in a side table (few lists are views), not in every list.
    void setView(Role r, const Value& owner);
    // A role that needs no owner: an atom's `filters`, whose string index finds a filter by its name, an
    // alist, which is indexed by key whatever the key is (a number is a key, not a position), and the lists that
    // hold an element once (client.screen, client.images, vis_contents: adding what is there is a no-op).
    void setRole(Role r) { role_ = r; }
    Value viewOwner() const;
    // An overlays or underlays list that holds its entries live rather than as snapshots: a mutable_appearance's own.
    bool liveEntries() const { return pad_ & 1; }
    void setLiveEntries() { pad_ |= 1; }

private:
    friend class Heap;
    static constexpr uint8_t kTracked = 1, kWatched = 2, kHooked = 4;
    void touchedMarked();
    void reportChanged();
    Value* data() const { return reinterpret_cast<Value*>(mem_) + head_; }
    void grow(uint32_t need);
    void trackedTouched() const;
    void assocAdded(const Value& key);
    void assocRemoved(const Value& key);

    uint64_t* mem_;
    uint32_t len_;
    uint32_t cap_;   // slots from mem_, including the head gap
    uint32_t head_;  // front removal advances this, so walking a list empty from the front is linear
    uint8_t role_;   // which special list this is (Heap::viewOwners_ says whose)
    uint8_t flags_;
    uint16_t pad_;
    AssocTable* assoc_;
};

}  // namespace within
