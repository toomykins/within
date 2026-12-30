// The map-bearing kinds: turf, area, obj and mob share this header after Datum's. See docs/ARCHITECTURE.md,
// "Objects and atoms". The VM owns every field; core only sizes the pools and spares a client's mob.
#pragma once

#include <cstdint>

#include "datum.h"

namespace within {

struct Atom : Datum {
    Atom* loc;       // weak: the container's own contents list holds the reference
    Value contents;  // lazily created; owns a reference to each thing inside
    uint32_t tile;   // turf only: flat grid index + 1
    uint32_t aflags;

    static constexpr uint32_t kClientLinked = 1;  // a mob a client controls is not freed at zero
    static constexpr uint32_t kViewFresh = 2;     // area only: the cached contents view still matches the map
    bool clientLinked() const { return aflags & kClientLinked; }
    // Creation number of an obj or mob made after the map loaded (0: not numbered).
    uint32_t netSeq() const { return aflags >> 16; }
    void setNetSeq(uint32_t n) { aflags = (aflags & 0xffffu) | (n << 16); }
};

}  // namespace within
