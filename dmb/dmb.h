// .dmb loader. The file is memory-mapped and never copied: the tables hold offsets into the mapping and decode on
// demand.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include <vector>

#include "bytecode.h"

namespace within::dmb {

class MappedFile;

struct Header {
    int version = 0;
    int minVersion = 0;
    int minBuild = 0;
    int blobStart = 0;
    std::string shebang;
};

struct Grid {
    int maxX = 0, maxY = 0, maxZ = 0;
};

struct ResourceRef {
    uint32_t resId;
    uint8_t kind;
};

// One length-prefixed record of the ciphered string region. Characters are decoded on demand.
struct StrRec {
    uint32_t off;  // start of the length word
    uint32_t cs;   // first character byte
    uint32_t n;    // character count
};

struct Type {
    int offset = 0;
    uint8_t kind = 0;
    uint32_t pathRef = 0, parentRef = 0, nameRef = 0, descRef = 0xffff;
    // Lists of the verbs and procs (indices of the proc table), the proc that builds the vars no constant can, and the
    // lists of overridden and declared vars.
    uint32_t verbList = 0xffff, procList = 0xffff, initThunk = 0xffff, constInit = 0xffff, varInit = 0xffff;
    uint32_t iconStateRef = 0xffff;
    uint32_t textRef = 0xffff;  // the compiled `text`; the compiler fills it with the name's first letter
    uint8_t dir = 0;
    float layer = 0;
    uint16_t apprFlags = 0;
    // Of common records (kind 0x01) only. 0xffff is unset; gender is 0 neuter, 1 male, 2 female, 3 plural.
    uint32_t maptextRef = 0xffff, suffixRef = 0xffff;
    uint16_t maptextW = 32, maptextH = 32;
    int16_t maptextX = 0, maptextY = 0;
    uint8_t gender = 0;
    uint32_t appearanceFlags = 0;
};

struct Proc {
    uint32_t gid = 0;  // its place in the proc table
    int offset = 0;
    std::string name, path;
    uint32_t nameRef = 0, pathRef = 0;
    std::vector<uint32_t> args;
    bool argsKnown = false;
    std::vector<uint32_t> locals;
    size_t bcOff = 0, bcLen = 0;  // bytecode bytes inside the mapping
    int wordBytes = 2;
    bool noWaitFor = false;
    uint32_t descFlags = 0;  // the proc descriptor's flags word (waitfor, background)
};

struct ArgSpec {
    uint32_t typeMask = 0;
    uint8_t filter = 0;
    uint8_t filterKind = 0;
    bool operator==(const ArgSpec&) const = default;
};

struct VerbInfo {
    uint16_t wireId = 0;  // the low 16 bits of gid
    int gid = 0;          // its place in the proc table
    std::string name;     // descriptor display name
    std::string path;     // real proc path
    std::string category, desc;
    std::vector<ArgSpec> args;
    uint8_t head = 0xff, src = 0;
    std::vector<uint8_t> flags;  // the flags field of its proc record, verbatim
};

// The world-object record (world.name/view/fps/mob/turf/area/hub).
struct WorldRecord {
    std::string name;
    int worldView = -1;  // DM radius
    int viewW = 0, viewH = 0;
    int fps = 0;
    int tickLag = 0;
    std::string hub, status;
    int32_t version = 0;
    uint32_t mobOrd = 0xffff, turfOrd = 0xffff, areaOrd = 0xffff;  // the first is an index of Dmb::mobVars
    std::string mobPath, turfPath, areaPath;
    uint32_t globalInit = 0xffff;  // the proc that sets the global vars no constant can
    int iconW = 32, iconH = 32;
    std::string commandText;
    uint32_t skin = 0xffff;  // the interface file, an index of Dmb::resourceRefs
};

// Compiled sight/see_in_dark/see_invisible defaults of one /mob type.
struct MobVars {
    int typeOrdinal = 0;
    uint16_t sight = 0;
    uint8_t seeInDark = 2;
    uint8_t seeInvisible = 0;
    bool isLong = false;
};

// ---- var-init entries, type constants, appearances, map ----

enum class VarKind : uint8_t {
    Null,
    Number,
    String,
    List,
    Other,
    TypePath,
    ProcPath,
    Resource,
    BuiltinPath,
};

// One decoded var-init entry (or const-override, or map-prefab `{var = val}` assignment).
struct TypeVar {
    int offset = 0;    // absolute file offset of the entry (0 for derived values)
    std::string name;  // resolved through CodeStrings
    uint32_t nameRef = 0;
    VarKind kind = VarKind::Null;
    float num = 0;
    std::string str;  // VarString value / VarBuiltinPath path
    uint16_t strRef = 0;
    uint8_t tag = 0;
    uint32_t rawVal = 0;
    int64_t typeOrd = 0;  // global Types ordinal for VarTypePath
    int64_t procOrd = 0;
    int64_t resIdx = 0;
};

struct VarDecl {
    int slot = 0;
    std::string name;
    uint16_t flags = 0;
};
constexpr uint16_t kVarDeclGlobal = 0x01, kVarDeclConst = 0x02, kVarDeclTmp = 0x04;

struct ApprVar {
    std::string name;
    uint16_t tag = 0;  // 0x2a number, 0x06 string, 0x00 null, 0x0c resource index, 0x3e list thunk index
    float num = 0;
    std::string str;
};

constexpr uint32_t kWorldDefaultIcon = 0xffff;

// Resource-reference kind bytes.
constexpr uint8_t kKindFile = 0x00, kKindMusic = 0x01, kKindSound = 0x02, kKindIcon = 0x03, kKindPng = 0x06,
                  kKindGif = 0x0d, kKindTtf = 0x0e;
// Appearance::mouseOpacity() values.
constexpr uint8_t kMouseOpacityNone = 0, kMouseOpacityIcon = 1, kMouseOpacityBBox = 2;

// What a type looks like, as its record holds it. Dmb::appearances has one for each type.
struct Appearance {
    std::string path, name;
    std::string suffix;  // the type's compiled suffix
    uint8_t kind = 0;
    bool hasAppearance = false;
    uint32_t iconStateRef = 0;
    std::string iconState;
    uint16_t maptextW = 0, maptextH = 0;
    uint32_t iconRef = 0;
    uint8_t flags = 0;
    float layer = 0;
    uint32_t iconResIndex = 0;
    std::vector<ApprVar> vars;
    // The type's compiled `color = list(...)` of 20 numbers: an inline payload of its record (empty when it has none).
    std::vector<float> colorMatrix;
    // Its compiled `transform = matrix(...)`: a to f, as a /matrix holds them (empty when it has none).
    std::vector<float> transform;
    std::string color;
    uint8_t dir = 0;
    uint16_t appearanceFlags = 0;
    uint8_t mouseOpacityBits = 0;
    // The type's mouse-proc bits as compiled into its flags word, sent as they are in the 0x26 flags: 0x800 a hover
    // proc (MouseEntered/Exited/Move/Wheel), 0x80000 MouseMove, 0x100000 MouseMove or MouseWheel.
    uint32_t mouseProcBits = 0;

    uint8_t mouseOpacity() const { return uint8_t((mouseOpacityBits + 1) & 3); }
    bool varNum(const std::string& name, float* out) const;
    bool varStr(const std::string& name, std::string* out) const;
};

// One map cell: its turf and its area, as indices of Map::protos.
struct Tile {
    uint32_t turfPop = 0xffff, areaPop = 0xffff;
};

struct Placement {
    int x = 0, y = 0, z = 0;
    uint32_t typeRef = 0;  // an index of Map::protos
    int typeOrd = 0;
};

// A type with the vars set on it in the map editor or in `new /T{var = val}`.
struct MapPopEntry {
    uint8_t tag = 0;
    uint32_t typeOrd = 0;  // as stored: for a mob an index of Dmb::mobVars
    int global = -1;       // the type's ordinal, -1 for a value that names none
    uint32_t overrideRef = 0xffff;
    bool isOverride = false;
    std::vector<TypeVar> overrideVars;
    // Vars that are not all numbers, texts or null (`network = list("x")`): code to run with src = the atom, in place
    // of overrideVars (left empty). thunkWc == 0 when there is none.
    int thunkOff = 0, thunkWc = 0;
};

struct Map {
    int maxX = 0, maxY = 0, maxZ = 0;
    std::vector<Tile> tiles;  // row-major, x fastest; empty after Dmb::releaseMapTiles()
    // {cell, list ordinal} of the cells whose legend entry names several turfs: see Dmb::turfsUnder.
    std::vector<std::pair<uint32_t, uint32_t>> turfStacks;
    std::vector<Placement> placements;
    std::vector<MapPopEntry> protos;

    // 1-based DM coordinates; null when out of range or released.
    const Tile* at(int x, int y, int z) const;
};

class Dmb {
public:
    ~Dmb();
    Dmb(const Dmb&) = delete;
    Dmb& operator=(const Dmb&) = delete;

    // On failure returns nullptr and sets *err.
    static std::unique_ptr<Dmb> load(const std::string& path, std::string* err);
    // Parses an in-memory image; the bytes must outlive the result unless takeOwnership.
    static std::unique_ptr<Dmb> parse(std::span<const uint8_t> data, std::string* err);
    static std::unique_ptr<Dmb> parseOwned(std::vector<uint8_t> data, std::string* err);

    // The turfs a map cell has below its own, as indices of map.protos in the list's order.
    std::vector<uint32_t> turfsUnder(uint32_t list) const;

    Header header;
    uint32_t formatFlags = 0;
    bool wide = false;
    bool loopChecksOff = false;
    bool sleepOffline = false;  // world/sleep_offline=1: the world stands still while nobody is connected
    bool worldViewUnset = false;
    uint32_t movementDescriptor = 0;
    Grid grid;
    std::vector<ResourceRef> resourceRefs;

    std::vector<StrRec> codeRecords;  // the string table
    std::vector<Type> types;
    std::vector<MobVars> mobVars;  // one for each /mob type, in the order a mob type constant counts them
    WorldRecord world;
    std::vector<Proc> procs;  // the world's own procs; the engine's are left out

    std::string sourcePath;  // absolute path load() read; "" for parse()

    std::vector<TypeVar> varInits;  // the var table: built-in consts, globals and type var defaults
    std::vector<int> listOffsets;   // file offset of each record of the list table
    std::vector<Appearance> appearances;
    Map map;

    // Var-init API. Each is a pure function of the image; callers that hit one per object should cache.
    std::vector<const TypeVar*> typeVarInits(int typeOrd) const;
    std::vector<TypeVar> typeConstOverrides(int typeOrd) const;
    std::vector<VarDecl> typeVarDecls(int typeOrd) const;
    const Type* typeByPath(const std::string& path) const;
    bool initThunk(int typeOrd, int* off, int* wordCount) const;  // bytecode offset, word count
    // The bytecode (offset, word count) of the list expression a verb argument's wire record numbers with its filter
    // byte (`in view(src)`, `in src.list`, `in global_list`); false when the world has no such expression.
    bool argExpr(int ordinal, int* off, int* wordCount) const {
        return ordinal >= 0 && size_t(ordinal) < argExprs_.size() &&
               procBody(argExprs_[size_t(ordinal)], off, wordCount);
    }
    bool globalInit(int* off, int* wordCount) const;
    // Global-var slots that procs use as a list (+=, -=, |=, &=, ^= on a 0xffdb ref).
    const std::set<int>& globalSlotsUsedAsList() const;

    // The type constant `new /T{var = val}` numbers.
    const MapPopEntry* modType(int i) const {
        return i < 0 || size_t(i) >= map.protos.size() ? nullptr : &map.protos[size_t(i)];
    }
    bool hasProcOverride(const std::string& name) const;
    bool typeTableTrusted() const;
    int iconSize() const { return world.iconW; }
    // The map is built once, at world start; its cells then cost 8 bytes each for nothing.
    void releaseMapTiles() const {
        auto& m = const_cast<Map&>(map);
        std::vector<Tile>().swap(m.tiles);  // `= {}` would keep the capacity
    }

    std::vector<VerbInfo> typeVerbInfo(const std::string& path) const;
    const VerbInfo* verbByWireId(uint16_t id) const;

    // Declared arg names of a proc; empty unless args are known.
    std::vector<std::string> procArgNames(const Proc& p) const;
    // The entries `global.vars` lists, as indices of varInits, in its order: by the string number of their names.
    struct GlobalVar {
        uint32_t entry = 0;
        bool isConst = false;
    };
    std::vector<GlobalVar> globalVarList() const;
    std::string varInitName(uint32_t slot) const;       // the name of the arg or local a proc lists as `slot`
    std::string procSetting(int gid, bool desc) const;  // `set category`, or `set desc`; empty without one
    const MobVars* mobVarsFor(int ord) const {
        for (const MobVars& m : mobVars)
            if (m.typeOrdinal == ord) return &m;
        return nullptr;
    }

    std::span<const uint8_t> raw() const { return raw_; }
    void dropResident() const;  // as Rsc::dropResident: a mapped image gives its read pages back

    // String access (decoded on demand).
    size_t codeStringsSize() const { return codeRecords.size(); }
    std::string codeStrings(size_t i) const;
    std::string codeString(int64_t ref, bool* ok = nullptr) const;  // "" and ok = false when there is no such string
    std::string typePath(const Type& t) const;
    std::string typeName(const Type& t) const;
    bool typeNameSet(const Type& t) const;      // false when the record carries no name at all, as against ""
    std::string typeDesc(const Type& t) const;  // the compiled desc, stored beside the name
    bool typeDescSet(const Type& t) const;
    // The compiled maptext and suffix: direct code-string refs, like icon_state.
    std::string typeMaptext(const Type& t) const {
        return t.maptextRef == 0xffff ? std::string() : codeString(t.maptextRef);
    }
    std::string typeSuffix(const Type& t) const {
        return t.suffixRef == 0xffff ? std::string() : codeString(t.suffixRef);
    }
    std::string typeIconState(const Type& t) const;
    bool typeText(const Type& t, std::string* out) const;  // false when the record carries no text

    Bytes bytecode(const Proc& p) const { return raw_.subspan(p.bcOff, p.bcLen); }
    std::vector<Instr> instrs(const Proc& p) const { return disassemble(bytecode(p), p.wordBytes); }

    // The proc table: the world's procs, the engine's own and nameless ones.
    int procCount() const { return int(procAt_.size()); }
    // {path, name}
    std::optional<std::pair<std::string, std::string>> procByGlobalIndex(int gid) const;

    // The type ordinals of mobVars.
    const std::vector<int>& mobEnum() const { return mobEnum_; }

    // Verb table: every /verb/* in the proc table bucketed by owner type, each bucket descending by wire id. Built on
    // first call.
    const std::map<std::string, std::vector<VerbInfo>>& verbsByOwnerType() const;

private:
    Dmb() = default;
    friend struct Loader;
    friend std::optional<VerbInfo> procAsVerb(const Dmb& d, uint16_t gid);

    std::unique_ptr<MappedFile> file_;
    std::vector<uint8_t> owned_;
    std::span<const uint8_t> raw_;
    int base_ = 0;
    // Filled once the load is complete; the type paths and their trust can no longer change after that.
    std::vector<std::string> typePaths_;
    bool typeTableTrusted_ = false;
    void cacheTypePaths();

    std::vector<int> procAt_;         // file offset of each record of the proc table
    std::vector<uint32_t> argExprs_;  // the verb-argument list expressions, as indices of the proc table
    std::vector<int> mobEnum_;
    uint32_t globalVars_ = 0xffff;  // the list of the global vars
    mutable std::map<std::string, std::vector<VerbInfo>> verbsByOwner_;
    mutable bool verbsDone_ = false;
    mutable bool typeIndexDone_ = false;
    mutable std::unordered_map<std::string, const Type*> typeIndex_;
    mutable std::unordered_map<int, const VerbInfo*> verbByGid_;
    mutable std::once_flag globalListOnce_;
    mutable std::set<int> globalListSlots_;

    uint32_t rd16(int64_t o) const;
    uint32_t rd32(int64_t o) const;
    int listWordBytes() const { return wide ? 4 : 2; }
    int varStride() const { return wide ? 9 : 7; }
    // The words of a list-table record; empty when there is no such record.
    struct List {
        const Dmb& d;
        int off = 0, size = 0;  // of the first word; in words
        uint32_t operator[](int i) const {
            const int64_t p = int64_t(off) + int64_t(i) * d.listWordBytes();
            return d.wide ? d.rd32(p) : d.rd16(p);
        }
        Bytes bytes() const { return d.raw_.subspan(size_t(off), size_t(size) * size_t(d.listWordBytes())); }
    };
    List list(uint32_t ord) const;
    bool procBody(uint32_t proc, int* off, int* wordCount) const;
    VerbInfo makeVerb(int gid) const;
    TypeVar decodeVarEntry(int o) const;
    bool applyConstTag(TypeVar* v, uint8_t tag, uint32_t val) const;
    std::vector<TypeVar> decodeOverrideInstrs(const std::vector<Instr>& instrs) const;
    std::vector<ApprVar> apprVars(uint32_t list) const;
};

// A type record's direction byte is one of the eight legal DM dir values.
bool legalTypeDir(uint8_t b);

// Ciphered-region decode helpers (exposed for tests).
std::string decryptRecord(std::span<const uint8_t> data, int off, int n, int base);

}  // namespace within::dmb
