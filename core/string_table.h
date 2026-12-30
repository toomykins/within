#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "value.h"

namespace within {

class DmString : public HeapObject {
public:
    std::string_view view() const { return {cstr(), len()}; }
    const char* cstr() const { return reinterpret_cast<const char*>(this + 1); }  // NUL-terminated
    uint32_t len() const { return lenFlags_ & 0x7fffffff; }
    uint32_t hash() const { return hash_; }
    bool pinned() const { return lenFlags_ >> 31; }

private:
    friend class StringTable;
    uint32_t hash_;
    uint32_t lenFlags_;
};
static_assert(sizeof(DmString) == 16);

class IdTable;

class StringTable {
public:
    explicit StringTable(IdTable& ids);
    ~StringTable();
    StringTable(const StringTable&) = delete;
    StringTable& operator=(const StringTable&) = delete;

    // Returns the one string with this text, owning a reference to it.
    Value intern(std::string_view text);
    // Looks without creating. Borrowed; null when the text is not live.
    DmString* find(std::string_view text) const;
    // Installs a .dmb string at its file id, pinned. Ids must not already be live; call before any
    // runtime intern, ascending. Equal text at two file ids keeps the first and aliases the second.
    DmString* loadPinned(uint32_t dmbId, std::string_view text);
    // Engine-owned text with no id of its own (var names the engine declares): pinned, never takes an id
    // a DM string would be given, and so never shows in a `\ref`. An existing equal string is pinned in place.
    DmString* pinEngine(std::string_view text);

    size_t size() const { return live_; }
    // Visits every live string.
    template <class F>
    void forEach(F f) const {
        for (size_t i = 0; i <= mask_; ++i)
            if (slots_[i]) f(*reinterpret_cast<const DmString*>(slots_[i] & 0x0000ffffffffffffULL));
    }
    size_t tableBytes() const { return (mask_ + 1) * sizeof(uint64_t); }

    void destroy(DmString* s);  // the zero path; heap.cpp only

private:
    uint64_t* probe(std::string_view text, uint32_t hash) const;
    DmString* make(std::string_view text, uint32_t hash, uint32_t id);
    void insertAt(uint64_t* slot, DmString* s);
    void rehash(size_t newCapacity);

    IdTable& ids_;
    uint64_t* slots_;  // DmString* with 16 hash bits in the top, 0 = empty
    size_t mask_;
    size_t live_ = 0;
};

uint32_t hashBytes(std::string_view s) noexcept;

}  // namespace within
