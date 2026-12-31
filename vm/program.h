// A loaded world as the interpreter sees it: types, procs and decoded code, and the loader's var tables
// (type defaults, init plans, globals) turned into the interpreter's own shapes.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/datum.h"
#include "core/heap.h"
#include "dmb/dmb.h"
#include "dmb/rsc.h"

namespace within::vm {

// One decoded instruction: 16 bytes, jump targets already instruction indices, constants resolved.
struct Ins {
    uint16_t op;
    uint8_t aux;
    uint8_t
        run;  // the path of the run loop that takes it, on its own or with those after it (loop.cpp); 0 is the handler
    uint32_t a;
    uint32_t b, c;
    // PUSHK / PUSHI16 / switch constants keep a non-owned Value's bits in b and c.
    uint64_t k() const { return uint64_t(b) | uint64_t(c) << 32; }
    void setK(uint64_t v) {
        b = static_cast<uint32_t>(v);
        c = static_cast<uint32_t>(v >> 32);
    }
};
static_assert(sizeof(Ins) == 16);

// A var-ref, decoded once. Nodes of one ref are indexes into Code::vr; Field nodes point at their sub-ref.
enum class VK : uint8_t {
    Usr,
    Src,
    ArgsList,
    Dot,
    ChainRecv,
    Arg,
    Local,
    Global,
    Field,
    ElemIdx,
    ElemLvalue,
    WorldVal,
    NullLit,
    BareField,
    BareMember,
    Initial,
    IsSaved,
    InitialOf,
    IsSavedOf,
    Then,    // sub becomes the receiver, then the node idx names is what is meant
    Callee,  // 0xfff1 `callee`, 0xfff0 `caller`
    AddrOf,
    Deref,
    Unsupported,
};
// What a var's name alone says about reading and writing it (Interp::nameTraits).
enum NameTrait : uint8_t {
    NT_KNOWN = 1,
    NT_READ = 2,      // a read of the slot is its value and nothing else
    NT_WRITE = 4,     // a write stores the value as it is and does nothing else
    NT_STATIC = 8,    // some type has a var/static or var/global of this name
    NT_KEYED = 16,    // its string id is its own, so ObjType::keyAt tells whether a slot is this var's
    NT_COMPUTED = 32  // loc, x, y, z, type: a thing without a slot of this name works it out
};
struct ProcInfo;
struct VRNode {
    VK kind;
    uint8_t memberTag = 0;  // Field: terminator tag 0xffdd..0xffe0 when the field word is a member marker
    // Of a Field or BareField: the last type met whose instances keep the var in a slot that holds all there is to it.
    // A slot of a type stays as it is, so the pair never goes stale; a turf made another in place has another type.
    mutable uint16_t cacheSlot = 0xffff;
    uint32_t idx = 0;                // Arg/Local/Global index, or the raw base word
    int32_t sub = -1;                // Field: sub-ref node; Initial/IsSaved: wrapped node
    mutable uint8_t traits = 0;      // NameTrait bits, 0 until the name has been looked at
    mutable uint8_t hint = 0;        // of the cached slot: where among the written vars it last was (Datum::at)
    uint16_t word = 0;               // Usr, Src, Dot, Arg, Local: its place in a Frame, in words; 0 for none
    const DmString* name = nullptr;  // Field/BareField: the var name
    union {
        mutable const ObjType* cacheType = nullptr;
        // Of a member call's receiver: the proc the call reaches on the type numbered cacheSlot.
        mutable ProcInfo* cacheProc;
    };
};

struct Code {
    std::vector<Ins> ins;  // a kNoTarget instruction ends it
    std::vector<VRNode> vr;
    std::vector<uint32_t> tab;          // switch and pick tables, flattened
    std::vector<const DmString*> file;  // reserved
    uint32_t maxLocal = 0;
    uint32_t maxStack = 0;  // the most operands its instructions leave
    bool defect = false;    // an operand shape the decoder does not model
    bool regular = false;   // each instruction is reached with one number of operands, whatever the path
};

class Program;
// What an instruction takes from the operand stack and leaves there; false for an opcode no handler runs.
bool stackEffect(const Code& c, const Ins& i, int64_t& pops, int64_t& pushes);
// Puts a kNoOperands instruction in the place of each one a damaged body can reach with too few operands.
void checkStack(Code& c);
// Chooses for each instruction the path of the run loop that takes it (loop.cpp).
void linkCode(Code& c, const ProcInfo& p, const Program& prog);

struct ProcInfo {
    uint32_t gid = 0;  // index into dmb.procs (the CALL procRef space); of a renamed verb, its place after them
    const dmb::Proc* d = nullptr;
    std::string path;      // /datum/foo/proc/bar
    std::string typePath;  // /datum/foo, or "" for a global proc
    int ownerType = -1;
    const DmString* name = nullptr;  // interned proc name
    const DmString* leaf = nullptr;  // the last segment of its path, which `set name` does not change
    uint32_t nargs = 0, nlocals = 0;
    bool waitfor = true;
    bool isVerb = false;
    bool ofIcon = false;                 // a proc of /icon, which the engine may have a body for
    ProcInfo* prevBody = nullptr;        // an earlier definition of the same proc on the same type
    std::unique_ptr<Code> code;          // decoded on first call
    const ProcInfo* renamed = nullptr;   // of a verb made by `new path(loc, name, desc)`: the proc at that path
    const DmString* desc = nullptr;      // and its own desc
    mutable ProcInfo* parent = nullptr;  // what `..()` in it reaches, once parentKnown
    mutable bool parentKnown = false;
};

// One step of instantiating an object, run root type first: a fresh list, a
// list of fixed length, or a compiler init thunk run with src = the object.
struct InitStep {
    enum Kind : uint8_t { List, Thunk, Set, Floats } kind;
    uint16_t slot = 0;
    uint32_t n = 0;             // Sized: the length
    ProcInfo* thunk = nullptr;  // Thunk
    Value val;                  // Set: a subtype's default written after an ancestor's init thunk has run
    std::shared_ptr<const std::vector<float>> nums =
        {};  // Floats: a fresh list of these numbers (a compiled `color` matrix)
};

struct TypeInfo {
    std::string path;
    int parent = -1;
    uint8_t kind = 0;
    std::unique_ptr<ObjType> ot;
    Value pathStr;                                         // interned path text
    std::unordered_map<const DmString*, ProcInfo*> procs;  // own procs by name
    std::unordered_map<const DmString*, ProcInfo*> verbs;  // own verbs by name
    // Own procs and verbs by path leaf.
    std::unordered_map<const DmString*, ProcInfo*> procLeaves, verbLeaves;
    std::vector<uint32_t> ownVerbs;  // every verb body defined on it, the newest first
    ProcInfo* textProc = nullptr;    // operator"", its own or inherited
    bool hasDel = false;
    mutable uint16_t bagHint = 0;  // vars an instance has written once its plan has run: its var bag is sized to this
    Tag tag = Tag::Datum;
    std::vector<InitStep> plan;  // everything an instance needs beyond the flat defaults, root first
    bool atomRooted = false;
    uint8_t animMove = 1;   // the compiled animate_movement of a movable type
    bool movable = false;   // under /atom/movable
    uint8_t atomKind = 0;   // 1 turf, 2 area, 3 obj, 4 mob, 0 not an atom
    uint8_t dirRule = 0;    // 1 movable, 2 image or mutable_appearance, 3 turf and area, 0 none of these
    uint8_t visFamily = 0;  // VisualFamily: how a write to a visual var is coerced
    // The value the type names (which is what initial() reads), by slot, where an instance starts with another:
    // `color = "#rrggbbaa"` starts as the plain colour with that alpha, `plane = 40000` as -25536. The type's default
    // is what the instance starts with, so that none has to store it.
    std::vector<std::pair<uint16_t, Value>> named;
    const Value& namedAt(uint16_t slot) const {
        for (const auto& e : named)
            if (e.first == slot) return e.second;
        return ot->defaultAt(slot);
    }
    std::shared_ptr<const std::vector<float>> colorMatrix;      // a compiled `color = list(...)`, before alpha goes in
    mutable std::vector<Value> varNames;                        // what `vars` lists, once it was asked for
    std::vector<const DmString*> temps;                         // var/tmp, likewise
    std::vector<const DmString*> consts;                        // var/const, inherited ones included
    std::vector<std::pair<const DmString*, uint32_t>> statics;  // var/global and var/static: name, global-table index
    uint8_t bkind = 0xff;  // the built-in value type this descends from (builtins.cpp), 0xff not yet known
};

// What the short paths to a var ask about a type.
enum TypeTrait : uint8_t {
    TT_SLOTS = 1,   // its vars are what their slots hold, but for those whose name says otherwise (NameTrait)
    TT_LOC = 2,     // an atom without a slot called loc
    TT_COORDS = 4,  // an atom without a slot called x, y or z
    TT_TYPE = 8,    // no slot called type
};

class Program {
public:
    Program(Heap& heap, const dmb::Dmb& d);
    ~Program();
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    Heap& heap;
    const dmb::Dmb& dmb;

    std::vector<std::unique_ptr<TypeInfo>> types;
    std::vector<uint8_t> typeTraits;                      // TypeTrait bits, by type
    std::unordered_set<const DmString*> staticNames;      // what some type has a var/static or var/global called
    std::vector<std::unique_ptr<ProcInfo>> procs;         // 1:1 with dmb.procs
    std::vector<std::unique_ptr<ProcInfo>> renamedVerbs;  // a proc-path value numbers these after procs
    ProcInfo* procAt(uint32_t id) const {                 // what a proc-path value names; null for none
        if (id < procs.size()) return procs[id].get();
        return id - procs.size() < renamedVerbs.size() ? renamedVerbs[id - procs.size()].get() : nullptr;
    }
    // The verb that is `from` under this name and desc, null for the one it has; the plain proc when both are its own.
    ProcInfo* renamedVerb(ProcInfo* from, const DmString* name, const DmString* desc);
    // `set desc` and `set category` of a proc; empty when it has none.
    std::string descOf(const ProcInfo& p) const;
    std::string categoryOf(const ProcInfo& p) const;
    // The verbs a type starts with, as proc-path values number them: its own, the newest first, then each ancestor's.
    std::vector<uint32_t> typeVerbs(int type) const;
    std::unordered_map<uint32_t, std::string> resNames_;  // resource id -> file name, read on first use
    bool resNamesLoaded_ = false;
    uint32_t iconCacheSeq_ = 0;
    std::vector<std::string> fileNames_;  // run-time file values, by id - kFileBase
    std::unordered_map<std::string, uint32_t> fileIds_;
    std::vector<const DmString*> codeStr;  // pinned code strings by file id

    const DmString* codeString(uint32_t id) const {
        id &= 0xffffff;
        return id < codeStr.size() ? codeStr[id] : nullptr;
    }
    int typeByPath(std::string_view path) const;
    int procByPath(std::string_view path) const;  // "/obj/thing/proc/hi"; -1 when the world declares none

    // The world's .rsc, mapped from beside the .dmb; null when there is none. A resource literal ('a.dmi') is
    // an immediate of tag 0x0c holding the record's ordinal plus one.
    std::unique_ptr<dmb::Rsc> rsc;
    Value resourceValue(uint32_t resId) const;          // null when the .rsc has no such record
    Value resourceByName(std::string_view name) const;  // null when no record is called that
    const dmb::RscResource* resourceOf(const Value& v) const;
    ProcInfo* textProc(int type) const { return type < 0 ? nullptr : types[size_t(type)]->textProc; }
    // Own proc on type t, else up the parent chain. Null when none. Answers are kept: the tables are complete once the
    // world is loaded, and every name in them is pinned, so text that comes to lie where a dead name lay is none either.
    ProcInfo* findProc(int type, const DmString* name) const {
        const uint64_t key = uint64_t(uint32_t(type)) << 43 | reinterpret_cast<uintptr_t>(name) >> 4;
        const Found& e = found_[(key ^ key >> 43 ^ key >> 13) & (kFound - 1)];
        return e.key == key ? e.proc : findProcSlow(type, name, key);
    }
    ProcInfo* findVerb(int type, const DmString* name) const;
    // What call(obj, "name") and hascall() reach: a verb by its name, then by its path leaf, then a proc the same way.
    ProcInfo* findCallable(int type, const DmString* name) const;
    // Next override above `from` for `..()`: the same name on the owner's parents.
    ProcInfo* parentProc(const ProcInfo* from) const {
        if (from && from->parentKnown) return from->parent;
        return findParentProc(from);
    }
    ProcInfo* globalProc(const DmString* name) const;
    int procForGlobal(uint32_t gid) const;
    const DmString* globalProcName(uint32_t gid) const;
    ProcInfo* worldNew() const { return worldNew_; }
    int typeCount() const { return static_cast<int>(types.size()); }
    // Whether `type` is `of` or descends from it; false when either is no type (-1).
    bool isA(int type, int of) const {
        if (size_t(type) >= spans_.size() || size_t(of) >= spans_.size()) return false;
        return spans_[size_t(type)].first - spans_[size_t(of)].first < spans_[size_t(of)].count;
    }

    // Decodes on first call. Never null for a body that exists.
    const Code& code(ProcInfo& p);

    // The built-in proc name for a CALL procRef at or beyond the bodies, "" when unresolvable.
    std::string builtinName(uint32_t procRef) const;

    // A proc's declared parameter names, from the loader's var-init table; empty when it has none.
    std::vector<std::string> paramNames(const ProcInfo& p) const;

    // The engine's own type for a pointer made by `&`: a datum holding the location (vars o, n, k, s).
    // The three types within makes for itself follow one another: pointers, savefiles, filters.
    bool isOwnType(uint32_t t) const { return t - static_cast<uint32_t>(ptrType) < 3; }
    int ptrType = -1;
    int matrixType = -1, alistType = -1;  // /matrix, /alist
    int calleeType = -1;                  // /callee
    int filterType = -1;  // a filter() value: `p`, the association of its parameters, and the `id` its copies share
    int saveType = -1;    // /savefile, which the compiled type table does not carry
    int pixlocType = -1;  // /pixloc, compiled or not
    int vectorType = -1;  // /vector, compiled or not
    // The compiler's global init thunk, run once before any map atom's New(); null when the world has none.
    ProcInfo* globalInit() const { return globalInit_; }
    // Seeds `globals` from the var-init array constants.
    void seedGlobals(std::vector<Value>& globals);
    static constexpr Tag kGlobalVarsTag = Tag(0x52);                       // whose vars `global.vars` lists
    std::unordered_map<const DmString*, dmb::Dmb::GlobalVar> globalNamed;  // what `global.vars` lists, by name

    // A synthetic proc over a bytecode region of the image (an init thunk). Memoised by offset.
    ProcInfo* thunkProc(int off, int wc);
    // The list expression a verb argument's filter byte numbers (`in view(src)`): run with src = the verb's src, it
    // returns the list. Null when the world has none by that number.
    ProcInfo* argExprProc(int ordinal) {
        int off = 0, wc = 0;
        return dmb.argExpr(ordinal, &off, &wc) ? thunkProc(off, wc) : nullptr;
    }
    // A resource value is Tag 0x0c with an index into the .dmb's resource-reference table; its text is the file
    // name the sibling .rsc records for that reference's id (empty when there is none).
    static constexpr uint8_t kResourceTag = 0x0c;
    const std::string& resourceName(uint32_t ref);
    // The result of an icon operator on a file is a new nameless icon: a resource past the reference table.
    static constexpr uint32_t kIconCacheBase = 0x800000;
    uint32_t newIconCache() { return kIconCacheBase + iconCacheSeq_++; }
    bool madeIcon(const Value& v) const {
        return v.immediateId() >= kIconCacheBase && v.immediateId() - kIconCacheBase < iconCacheSeq_;
    }
    // A file value made at run time by file("path"): a resource past the reference table, named by the path.
    static constexpr uint32_t kFileBase = 0x400000;
    Value fileValue(const std::string& path);
    bool isResource(const Value& v) const { return static_cast<uint8_t>(v.tag()) == kResourceTag; }
    bool resourceIsFile(uint32_t ref) const {
        return ref < dmb.resourceRefs.size() || (ref >= kFileBase && ref < kIconCacheBase);
    }
    bool resourceIsIcon(uint32_t ref);
    // The declared type slot of an engine var, interned; null Value types stay null.
    Value constantFor(uint8_t tag, uint32_t ref) const;
    void declareProcs();
    void ownTransforms();
    Value defaultFor(const dmb::TypeVar& v);

    // Names the engine owns on atoms and datums, interned once.
    struct Names {
        const DmString *name, *loc, *contents, *x, *y, *z, *density, *dir, *overlays, *underlays, *vis_contents,
            *vis_locs, *verbs, *type, *parent_type, *tag, *vars, *icon_size, *view, *transform, *filters, *appearance,
            *key, *ckey, *screen, *images, *color, *alpha, *group, *len;
        const DmString *world_time, *tick_usage, *tick_lag, *timeofday;  // null when nothing in the world is called so
        const DmString* toText;  // `operator""`, or null when the world has none
    } nm{};

private:
    struct Found {
        uint64_t key = ~uint64_t(0);  // the type over the name's address, whose low four bits and top bits are 0
        ProcInfo* proc = nullptr;
    };
    static constexpr size_t kFound = 8192;
    bool keepFound_ = false;  // the tables of procs are complete, and a type fits the key's 21 bits
    mutable std::vector<Found> found_ = std::vector<Found>(kFound);
    ProcInfo* findProcSlow(int type, const DmString* name, uint64_t key) const;
    ProcInfo* findParentProc(const ProcInfo* from) const;
    std::string procText(const ProcInfo& p, bool desc) const;
    std::unique_ptr<Code> decode(ProcInfo& p);
    std::map<std::tuple<uint32_t, const DmString*, const DmString*>, ProcInfo*> renamedBy_;
    std::unordered_map<const DmString*, ProcInfo*> globalProcs_;
    mutable std::vector<std::pair<bool, const DmString*>> gidNames_;  // by gid: whether it was looked up, and the name
    ProcInfo* worldNew_ = nullptr;
    std::unordered_map<std::string, int> typeIdx_;
    mutable std::unordered_map<std::string_view, int> procIdx_;  // filled on first use
    ProcInfo* globalInit_ = nullptr;
    std::unordered_map<int, ProcInfo*> thunks_;
    std::vector<std::unique_ptr<ProcInfo>> thunkStore_;
    std::vector<std::unique_ptr<dmb::Proc>> thunkDmb_;
    void declareVars(int ord, TypeInfo& ti, const TypeInfo* parent);
    void findTraits();
    struct Span {
        uint32_t first = 0, count = 0;  // its number, and how many numbers from there on it and its descendants have
    };
    std::vector<Span> spans_;  // by type
    void numberTypes();
    std::vector<std::string> sizedNames_;
    std::unordered_map<uint32_t, int> rscById_;
    std::unordered_map<std::string, int> rscByName_;
    std::unordered_map<uint32_t, uint32_t> refById_;  // resource id -> place in the world's resource table
    std::vector<int> mobEnum_;
};

}  // namespace within::vm
