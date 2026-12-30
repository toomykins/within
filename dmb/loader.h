#pragma once
// The container, read front to back. After the two header lines (offsets below are counted from the first of them):
//
//   u32 flags (0x40000000: wide), [u32 movement descriptor, flag 0x80000000]
//   u16 maxx, maxy, maxz
//   map cells      runs of [turf][area][list of turfs under it][u8 cells] until every cell is named
//   u32            total length of the strings
//   types          count, records (readType)
//   mobs           count, [type][ref][u8 sight, or with 0x80: u32 sight, u8 see_in_dark, u8 see_invisible]
//   strings        count, [u16 length ^ position][text ^ position]; u32 hash
//   lists          count, [u16 n][n words]
//   procs          count, records (readProc)
//   vars           count, [u8 tag][u32 value][name]
//   u32            the list of the global vars' slots and flags
//   argument exprs count, procs that evaluate a verb argument's `in` list
//   prefabs        count, [u8 tag][u32 type][proc that sets the edited vars]
//   placements     u32 count, [u16 cells since the last one][prefab]
//   world          one record (readWorld)
//   resources      count, [u32 id][u8 kind]
//
// Counts, words and indices are u16, or u32 in a wide container; 0xffff is "none" in both. Fields that came with a
// later compiler are present by the "world bin" or "min compatibility" version of the header.
#include <string>
#include <vector>

#include "reader.h"
#include "dmb.h"

namespace within::dmb {

constexpr uint32_t kNone = 0xffff;

struct TypeRecord {
    uint32_t path = kNone, parent = kNone, name = kNone, desc = kNone, icon = kNone, iconState = kNone;
    uint8_t dir = 2, kind = 1;
    uint32_t text = kNone, maptext = kNone;
    uint16_t maptextW = 32, maptextH = 32, maptextX = 0, maptextY = 0;
    uint32_t suffix = kNone;
    uint64_t flags = 0;
    uint32_t verbs = kNone, procs = kNone, initProc = kNone, constInit = kNone, varInit = kNone;
    float layer = 0;
    int transformAt = 0, colorAt = 0;  // where the numbers are, 0 without
    uint32_t look = kNone;
};

struct ProcRecord {
    uint32_t path = kNone, name = kNone, desc = kNone, category = kNone;
    uint8_t head = 0, src = 0;
    uint32_t flags = 0;
    int flagsAt = 0, flagsLen = 0;
    uint32_t body = kNone, locals = kNone, args = kNone;
};

ProcRecord readProc(Reader& r, int version);

struct Loader {
    Dmb& d;
    explicit Loader(Dmb& dd) : d(dd) {}
    bool run(std::string* err);

    // Offsets of the sections that are decoded once the strings are known.
    int cells = 0, types = 0, vars = 0, prefabs = 0, placements = 0;
    uint32_t typeCount = 0, varCount = 0, prefabCount = 0, placementCount = 0;

    bool readHeader(std::string* err);
    const char* readSections();  // null, or what is wrong
    const char* readCells(Reader& r);
    TypeRecord readType(Reader& r) const;
    void readMobs(Reader& r);
    void readStrings(Reader& r);
    void readWorld(Reader& r);

    void loadTypes();
    void loadProcs();
    void loadVars();
    void loadPrefabs();
    void loadMap();
    void loadWorldTypes();
    Appearance appearanceOf(const TypeRecord& t) const;
    std::string typeUnder(uint32_t ord, const char* root) const;
};

}  // namespace within::dmb
