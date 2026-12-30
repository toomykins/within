#include "string_table.h"

#include <cstdlib>
#include <new>
#include <stdexcept>

#include "heap.h"

namespace within {

namespace {

constexpr size_t kInitialSlots = 1024;
constexpr uint64_t kPtrMask = 0x0000ffffffffffffULL;

DmString* ptrOf(uint64_t e) { return reinterpret_cast<DmString*>(e & kPtrMask); }
uint64_t entry(DmString* s, uint32_t hash) { return (uint64_t(hash >> 16) << 48) | reinterpret_cast<uintptr_t>(s); }

uint64_t load64(const char* p) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    return v;
}

}  // namespace

uint32_t hashBytes(std::string_view s) noexcept {
    constexpr uint64_t kMul = 0xff51afd7ed558ccdULL;
    const char* p = s.data();
    size_t n = s.size();
    uint64_t h = 0x9e3779b97f4a7c15ULL ^ n;
    while (n >= 8) {
        h = (h ^ load64(p)) * kMul;
        h ^= h >> 32;
        p += 8;
        n -= 8;
    }
    if (n) {
        uint64_t k = 0;
        std::memcpy(&k, p, n);
        h = (h ^ k) * kMul;
        h ^= h >> 32;
    }
    h *= kMul;
    return static_cast<uint32_t>(h ^ (h >> 32));
}

StringTable::StringTable(IdTable& ids) : ids_(ids), mask_(kInitialSlots - 1) {
    slots_ = static_cast<uint64_t*>(std::calloc(kInitialSlots, sizeof(uint64_t)));
    if (!slots_) throw std::bad_alloc();
}

StringTable::~StringTable() {
    for (size_t i = 0; i <= mask_; ++i)
        if (slots_[i]) std::free(ptrOf(slots_[i]));
    std::free(slots_);
}

uint64_t* StringTable::probe(std::string_view text, uint32_t hash) const {
    const uint64_t tag = hash >> 16;
    for (size_t i = hash & mask_;; i = (i + 1) & mask_) {
        uint64_t e = slots_[i];
        if (!e) return &slots_[i];
        if ((e >> 48) != tag) continue;
        DmString* s = ptrOf(e);
        if (s->hash() == hash && s->view() == text) return &slots_[i];
    }
}

DmString* StringTable::make(std::string_view text, uint32_t hash, uint32_t id) {
    if (text.size() > 0x7fffffffu) throw std::length_error("text too long");
    void* mem = std::malloc(sizeof(DmString) + text.size() + 1);
    if (!mem) throw std::bad_alloc();
    auto* s = static_cast<DmString*>(mem);
    s->rc = 0;
    s->setIdKind(id, Tag::String);
    s->hash_ = hash;
    s->lenFlags_ = static_cast<uint32_t>(text.size());
    char* bytes = reinterpret_cast<char*>(s + 1);
    if (!text.empty()) std::memcpy(bytes, text.data(), text.size());
    bytes[text.size()] = 0;
    return s;
}

void StringTable::insertAt(uint64_t* slot, DmString* s) {
    *slot = entry(s, s->hash());
    ++live_;
}

void StringTable::rehash(size_t newCapacity) {
    uint64_t* fresh = static_cast<uint64_t*>(std::calloc(newCapacity, sizeof(uint64_t)));
    if (!fresh) throw std::bad_alloc();
    size_t newMask = newCapacity - 1;
    for (size_t i = 0; i <= mask_; ++i) {
        uint64_t e = slots_[i];
        if (!e) continue;
        size_t j = ptrOf(e)->hash() & newMask;
        while (fresh[j]) j = (j + 1) & newMask;
        fresh[j] = e;
    }
    std::free(slots_);
    slots_ = fresh;
    mask_ = newMask;
}

Value StringTable::intern(std::string_view text) {
    uint32_t hash = hashBytes(text);
    uint64_t* slot = probe(text, hash);
    if (*slot) return Value::of(ptrOf(*slot));
    if ((live_ + 1) * 10 > (mask_ + 1) * 7) {
        rehash((mask_ + 1) * 2);
        slot = probe(text, hash);
    }
    DmString* s = make(text, hash, 0);
    s->setIdKind(ids_.alloc(s), Tag::String);
    insertAt(slot, s);
    return Value::of(s);
}

DmString* StringTable::find(std::string_view text) const {
    uint64_t e = *probe(text, hashBytes(text));
    return e ? ptrOf(e) : nullptr;
}

DmString* StringTable::loadPinned(uint32_t dmbId, std::string_view text) {
    uint32_t hash = hashBytes(text);
    uint64_t* slot = probe(text, hash);
    if (*slot) {
        ids_.place(dmbId, ptrOf(*slot));
        return ptrOf(*slot);
    }
    if ((live_ + 1) * 10 > (mask_ + 1) * 7) {
        rehash((mask_ + 1) * 2);
        slot = probe(text, hash);
    }
    DmString* s = make(text, hash, dmbId);
    s->lenFlags_ |= 0x80000000u;
    ids_.place(dmbId, s);
    insertAt(slot, s);
    return s;
}

DmString* StringTable::pinEngine(std::string_view text) {
    uint32_t hash = hashBytes(text);
    uint64_t* slot = probe(text, hash);
    if (*slot) {
        DmString* e = ptrOf(*slot);
        e->lenFlags_ |= 0x80000000u;
        return e;
    }
    if ((live_ + 1) * 10 > (mask_ + 1) * 7) {
        rehash((mask_ + 1) * 2);
        slot = probe(text, hash);
    }
    DmString* s = make(text, hash, 0xffffffu);
    s->lenFlags_ |= 0x80000000u;
    insertAt(slot, s);
    return s;
}

void StringTable::destroy(DmString* s) {
    uint64_t* slot = probe(s->view(), s->hash());
    size_t i = static_cast<size_t>(slot - slots_);
    // Backward-shift deletion: no tombstones, so churn from string building cannot degrade probes.
    for (size_t j = (i + 1) & mask_; slots_[j]; j = (j + 1) & mask_) {
        size_t home = ptrOf(slots_[j])->hash() & mask_;
        if (((j - home) & mask_) >= ((j - i) & mask_)) {
            slots_[i] = slots_[j];
            i = j;
        }
    }
    slots_[i] = 0;
    --live_;
    ids_.free(s->id());
    std::free(s);
}

}  // namespace within
