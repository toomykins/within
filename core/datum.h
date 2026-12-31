// Datum base and the type tree slice core needs.
#pragma once

#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

#include "value.h"

namespace within {

// One DM type. The VM fills it from the loader's tables, then treats it as immutable.
//
// A slot is a stable index along the inheritance chain: a child's slots extend its parent's, so a
// slot read off a base type is valid on every subtype. Var names resolve through slotOf(name), an
// interned-pointer lookup; the VM caches that per call site.
class ObjType {
public:
    static constexpr uint16_t kNoSlot = 0xffff;

    explicit ObjType(ObjType* parent = nullptr);
    ~ObjType();

    ObjType* parent() const { return parent_; }
    uint16_t slotCount() const { return nslots_; }
    const Value& defaultAt(uint16_t slot) const { return dflt_[slot]; }
    uint32_t keyAt(uint16_t slot) const { return keyp_[slot]; }

    // Declares a var, or re-initialises an inherited one. Returns its slot. name must be interned
    // and outlive the type (a pinned .dmb string).
    uint16_t declare(const Value& name, Value initial);
    void setDefault(uint16_t slot, Value v);
    uint16_t slotOf(const DmString* name) const;
    // The name a slot was declared with, up the parent chain; null past the last slot.
    const DmString* nameAt(uint16_t slot) const;

    bool isSubtypeOf(const ObjType* t) const;
    size_t bytes() const;  // this type's own storage: defaults, keys, own-var index
    // Lets go of the values. A default may be a datum, whose own type must still be there when it goes.
    void dropDefaults();
    // Gives back the slack the declarations grew into; call once the type is complete.
    void seal();

    bool vmHandlesZero = false;
    // Instances made so far. A type made in bulk (a map's turfs) gets the room its instances will need up front, see
    // Datum::growBag.
    uint32_t made = 0;
    // The VM's number and traits of the type, here where a read of a var has the type at hand.
    uint32_t vmIndex = ~uint32_t(0);
    uint8_t vmTraits = 0;

private:
    struct Own {
        const DmString* name;
        uint16_t slot;
    };
    // The defaults and keys are shared with the parent until this type changes one (most types add no var, and
    // many change no default): a copy per type of a couple of hundred slots is 60 MB on a large world.
    void sync();
    std::vector<Value>& ownDefaults();
    std::vector<uint32_t>& ownKeys();
    ObjType* parent_;
    std::shared_ptr<std::vector<Value>> defaults_;
    std::shared_ptr<std::vector<uint32_t>> keys_;  // per slot: the name's string id
    const Value* dflt_ = nullptr;                  // defaults_->data(), kept for the read path
    const uint32_t* keyp_ = nullptr;
    uint16_t nslots_ = 0;
    std::vector<Own> own_;  // sorted by name pointer; only the vars declared at this type
};

class Datum : public HeapObject {
public:
    ObjType* type() const { return type_; }
    bool deleted() const { return flags_ & kDeleted; }
    uint16_t writtenVars() const { return n_; }
    uint16_t bagCapacity() const { return cap_; }
    size_t bagBytes() const;                   // bytes behind the header, allocator overhead included
    static size_t bagPoolBytes();              // what the small-bag pools hold from malloc, in use or free
    static size_t bagPoolBytes(uint16_t cap);  // the pool of bags with this capacity alone
    // The i-th written var, in slot order.
    uint16_t writtenSlot(uint16_t i) const { return slots()[i]; }
    const Value& writtenValue(uint16_t i) const { return vals()[i]; }

    // Instance value if written, else the type default. A pending or shared list is made first.
    const Value& get(uint16_t slot) const;
    // The same for a slot the type has, or null where get() has a list to make. `hint` is where the slot was, or would
    // go, among the written ones the last time, and is set when that no longer holds.
    const Value* at(uint16_t slot, uint8_t& hint) const {
        if (!mayHold(slot)) return &type_->defaultAt(slot);
        const uint16_t* s = slots();
        uint32_t i = hint;
        if (i > n_ || (i < n_ && s[i] < slot) || (i && s[i - 1] >= slot)) [[unlikely]] {
            for (i = 0; i < n_ && s[i] < slot;) ++i;
            hint = static_cast<uint8_t>(i < 0xff ? i : 0xff);
        }
        if (i == n_ || s[i] != slot) return &type_->defaultAt(slot);
        const Value* v = vals() + i;
        return isMarker(v->bits()) ? nullptr : v;
    }
    // The bits get() would read, without making a pending list.
    uint64_t peekBits(uint16_t slot) const;
    // As get, but a shared list stays shared: the immutable list itself comes back (never write to it, never hand it
    // to DM). For readers that only look, so that looking does not give each atom a list of its own.
    const Value& peek(uint16_t slot) const;
    void set(uint16_t slot, Value v);
    // Makes room for n written vars in one allocation.
    void reserveBag(uint16_t n);

    // Becomes another type in place, written vars dropped (`new /turf/T(existingTurf)`): the id stays.
    void retype(ObjType* t);

    // A var holding a fresh empty list that nothing has read yet. The list's id is taken now, so ids come out in the
    // order they always did, and the list itself is made by the first read. Most such lists are never touched.
    void setPendingList(uint16_t slot);
    static constexpr uint64_t kPendingListTag = 0x7e;  // top byte of the slot's bits; the low 24 are the list id
    // The list a pending marker with this id stands for, made now; null if no var here holds that marker.
    List* materializeId(uint32_t id);
    static bool isPendingList(uint64_t bits) { return (bits >> 56) == kPendingListTag; }

    // A var holding a list that other atoms hold too, immutable until this one writes it (Heap::shareList). The slot
    // carries a marker naming the shared entry and counts as one of its users; a read that may write (get) swaps in a
    // private copy, so DM never sees a shared list.
    static constexpr uint64_t kSharedListTag = 0x7f;
    static bool isSharedList(uint64_t bits) { return (bits >> 56) == kSharedListTag; }
    static bool isMarker(uint64_t bits) { return (bits >> 56) - kPendingListTag <= 1; }
    // The shared entry this slot holds (0 for none). setSharedList takes over one use the caller already counted.
    uint32_t sharedIdAt(uint16_t slot) const;
    void setSharedList(uint16_t slot, uint32_t id);

    // Visits the written slots, for the del() sweep.
    void eachSlot(void (*fn)(void* ctx, Value& slot), void* ctx);

    // A watched datum reports its next change (a var written, its type changed, its teardown or its free) once
    // to Heap::watchLog, and stops being watched.
    void watch() { flags_ |= kWatched; }
    bool watched() const { return flags_ & kWatched; }
    // An animated datum reports its end once to Heap::animatedGone.
    void markAnimated() { flags_ |= kAnimated; }
    // Whether DM gave this thing a `dir` of its own, and whether image()'s dir argument did (that one holds on an
    // overlay too, which otherwise faces as its wearer does).
    static constexpr uint32_t kDirSet = 32, kDirFixed = 64;
    uint32_t dirState() const { return flags_ & (kDirSet | kDirFixed); }
    void setDirState(uint32_t s) {
        if (s == dirState()) return;
        noteChanged();
        flags_ = (flags_ & ~(kDirSet | kDirFixed)) | s;
    }
    void noteDir(uint32_t s) { setDirState(dirState() | s); }
    // A static appearance: shared by everything that wears the look and never written again.
    void freeze() { flags_ |= kFrozen; }
    bool frozen() const { return flags_ & kFrozen; }
    bool onScreen() const { return flags_ & kOnScreen; }
    void setOnScreen(bool on) {
        if (on == onScreen()) return;
        noteChanged();
        flags_ ^= kOnScreen;
    }
    void noteGone() {
        if (flags_ & (kAnimated | kFrozen)) [[unlikely]]
            reportGone();
    }
    void noteChanged() {
        if (flags_ & kWatched) [[unlikely]]
            reportChanged();
    }

    uint32_t vmFlags = 0;  // the VM's own bits
    uint32_t vmAux = 0;    // a second VM word, in what was tail padding (the header stays 40 bytes)

    // The VM keeps what two atom vars decide, by tile: `opacity` for sight and `luminosity` for light. A write to either
    // slot of an atom, a retype and an atom's teardown reach HeapHooks::atomVarTouched, which knows the tile. watchEpoch
    // is bumped by what clears vars without that hook (a del() sweep, for each thing it finds holding the target), so a
    // cache can tell that all of it may be stale.
    static inline uint16_t watchSlot = 0xffff, lightSlot = 0xffff;
    static inline uint64_t watchEpoch = 0;
    void atomVarTouched();

private:
    friend class Heap;
    static constexpr uint32_t kDeleted = 1, kWatched = 2;
    // The top half of flags_ has a bit for each written slot, by its number modulo 16: most reads of a default see there
    // that the slot is not among the written ones, without a look at the bag. A bit may outlive its slot.
    static constexpr uint32_t writtenBit(uint16_t slot) { return 0x10000u << (slot & 15); }
    bool mayHold(uint16_t slot) const { return flags_ & writtenBit(slot); }
    static constexpr uint32_t kAnimated = 16, kFrozen = 128, kOnScreen = 512;
    void reportChanged();
    void reportGone();

    Value* vals() const { return reinterpret_cast<Value*>(mem_); }
    uint16_t* slots() const { return reinterpret_cast<uint16_t*>(vals() + cap_); }
    int find(uint16_t slot) const;
    void growBag();
    // A bag of up to 16 slots comes from a pool sized to it, without malloc's header and rounding.
    static void* bagAlloc(uint16_t cap);
    static void bagFree(void* mem, uint16_t cap);
    Value& materialize(int i);

    ObjType* type_;
    void* mem_;  // Value[cap_] then uint16_t[cap_], the slots sorted
    uint16_t n_;
    uint16_t cap_;
    uint32_t flags_;
};

}  // namespace within
