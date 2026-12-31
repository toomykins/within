// A DM value: 8 bytes, reference-counted with immediate release. See docs/ARCHITECTURE.md, "Values".
#pragma once

#include <bit>
#include <cstdint>
#include <cstring>
#include <utility>

#ifndef WITHIN_ATOMIC_RC
#define WITHIN_ATOMIC_RC 0
#endif
#if WITHIN_ATOMIC_RC
#include <atomic>
#endif

namespace within {

static_assert(sizeof(void*) == 8, "the 8-byte Value packs a pointer beside its tag");

enum class Tag : uint8_t {
    Null = 0x00,
    Turf = 0x01,
    Obj = 0x02,
    Mob = 0x03,
    Area = 0x04,    // counted, never freed at zero
    Client = 0x05,  // counted, never freed at zero
    String = 0x06,
    MobType = 0x08,
    ObjType = 0x09,
    TurfType = 0x0a,
    AreaType = 0x0b,
    Image = 0x0d,
    World = 0x0e,
    List = 0x0f,
    DatumType = 0x20,
    Datum = 0x21,
    Savefile = 0x23,
    Number = 0x2a,
    Appearance = 0x3a,
    Gone = 0x7c,  // the src of a proc whose src is deleted: neither null nor anything else, and never on the heap
};

class DmString;
class List;
class Datum;

struct HeapObject {
    uint32_t rc;
    uint32_t idKind;

    uint32_t id() const { return idKind & 0xffffff; }
    Tag tag() const { return static_cast<Tag>(idKind >> 24); }
    void setIdKind(uint32_t id, Tag t) { idKind = id | (uint32_t(t) << 24); }
};

inline constexpr uint32_t kDyingRc = 0x70000000;

namespace detail {
void onZero(HeapObject* o);  // heap.cpp

inline void incref(HeapObject* o) {
#if WITHIN_ATOMIC_RC
    std::atomic_ref<uint32_t>(o->rc).fetch_add(1, std::memory_order_relaxed);
#else
    ++o->rc;
#endif
}

// True when this dropped the last reference.
inline bool decrefIsZero(HeapObject* o) {
#if WITHIN_ATOMIC_RC
    return std::atomic_ref<uint32_t>(o->rc).fetch_sub(1, std::memory_order_acq_rel) == 1;
#else
    return --o->rc == 0;
#endif
}

inline void decref(HeapObject* o) {
    if (decrefIsZero(o)) [[unlikely]]
        onZero(o);
}
}  // namespace detail

class Value {
public:
    constexpr Value() noexcept = default;
    Value(const Value& o) noexcept : bits_(o.bits_) {
        if (isHeap()) detail::incref(ptr());
    }
    Value(Value&& o) noexcept : bits_(o.bits_) { o.bits_ = 0; }
    ~Value() {
        if (isHeap()) detail::decref(ptr());
    }

    // Stores first, releases after: a Del() run by this assignment already sees the new value.
    Value& operator=(const Value& o) noexcept {
        Value keep(o);
        swap(keep);
        return *this;
    }
    Value& operator=(Value&& o) noexcept {
        Value keep(std::move(o));
        swap(keep);
        return *this;
    }
    void swap(Value& o) noexcept { std::swap(bits_, o.bits_); }

    static Value number(float f) noexcept {
        return fromBits((uint64_t(Tag::Number) << 56) | std::bit_cast<uint32_t>(f));
    }
    // A non-refcounted id: a turf, a type path, a proc path.
    static Value immediate(Tag t, uint32_t id) noexcept { return fromBits((uint64_t(t) << 56) | id); }
    // Takes a new reference.
    static Value of(HeapObject* o) noexcept {
        Value v = adopt(o);
        detail::incref(o);
        return v;
    }
    // Takes over a reference the caller already owns.
    static Value adopt(HeapObject* o) noexcept {
        return fromBits(((uint64_t(o->idKind >> 24) | 0x80) << 56) | reinterpret_cast<uintptr_t>(o));
    }

    Tag tag() const noexcept { return static_cast<Tag>((bits_ >> 56) & 0x7f); }
    bool isNull() const noexcept { return bits_ == 0; }
    bool isNumber() const noexcept { return bits_ >> 32 == uint64_t(Tag::Number) << 24; }
    bool isString() const noexcept { return tag() == Tag::String; }
    bool isList() const noexcept { return tag() == Tag::List; }
    bool isHeap() const noexcept { return static_cast<int64_t>(bits_) < 0; }

    float num() const noexcept { return std::bit_cast<float>(static_cast<uint32_t>(bits_)); }
    uint32_t immediateId() const noexcept { return static_cast<uint32_t>(bits_); }
    HeapObject* ptr() const noexcept { return reinterpret_cast<HeapObject*>(bits_ & 0x00ffffffffffffffULL); }
    DmString* str() const noexcept { return reinterpret_cast<DmString*>(ptr()); }
    List* list() const noexcept { return reinterpret_cast<List*>(ptr()); }
    Datum* datum() const noexcept { return reinterpret_cast<Datum*>(ptr()); }

    // Same bits: same number encoding, same object, and, because strings are interned, same text.
    // This is `==` for strings and refs; numbers need DM's float comparison in the VM (-0 == 0, NaN).
    bool identical(const Value& o) const noexcept { return bits_ == o.bits_; }
    uint64_t bits() const noexcept { return bits_; }

    // Hands the owned reference to the caller and leaves null. For moving between raw slots.
    uint64_t releaseBits() noexcept { return std::exchange(bits_, 0); }
    static Value fromBits(uint64_t b) noexcept {
        Value v;
        v.bits_ = b;
        return v;
    }

private:
    uint64_t bits_ = 0;
};

static_assert(sizeof(Value) == 8);

inline uint32_t refWord(const Value& v) noexcept {
    if (v.isHeap()) return uint32_t(v.tag()) << 24 | v.ptr()->id();
    if (v.tag() == Tag::World && v.immediateId() == 0) return uint32_t(Tag::World) << 24;
    // A type path is its own id under its kind's tag, so \ref tells paths apart.
    switch (uint8_t(v.tag())) {
        case uint8_t(Tag::MobType):
        case uint8_t(Tag::ObjType):
        case uint8_t(Tag::TurfType):
        case uint8_t(Tag::AreaType):
        case uint8_t(Tag::DatumType):
        case 0x28: return uint32_t(v.tag()) << 24 | (v.immediateId() & 0xffffff);
        default: break;
    }
    return 0;
}

// DM truthiness of the kinds core can decide; the empty string is false, like zero and null.
bool truthySlow(const Value& v) noexcept;
inline bool truthy(const Value& v) noexcept {
    // Null and numbers: false when nothing but the sign is set.
    if (v.isNull() || v.isNumber()) return static_cast<uint32_t>(v.bits()) << 1 != 0;
    return truthySlow(v);
}

// refcount(x) as DM reads it, where x is the operand: the operand itself does not count.
// A non-heap kind and a string read 0.
inline uint32_t dmRefcount(const Value& operand) noexcept {
    if (!operand.isHeap() || operand.isString()) return 0;
    return operand.ptr()->rc - 1;
}

}  // namespace within
