// A loaded world as the interpreter sees it: types, procs and decoded code, and the loader's var tables
// (type defaults, init plans, globals) turned into the interpreter's own shapes.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "core/datum.h"
#include "core/heap.h"
#include "dmb/dmb.h"
#include "dmb/rsc.h"

namespace within::vm {

// One decoded instruction: 16 bytes, jump targets already instruction indices, constants resolved.
struct Ins {
    uint16_t op;
    uint16_t aux;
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
struct VRNode {
    VK kind;
    uint8_t memberTag = 0;  // Field: terminator tag 0xffdd..0xffe0 when the field word is a member marker
    uint16_t cacheSlot = 0xffff;
    uint32_t idx = 0;                // Arg/Local/Global index, or the raw base word
    int32_t sub = -1;                // Field: sub-ref node; Initial/IsSaved: wrapped node
    const DmString* name = nullptr;  // Field/BareField: the var name
    const ObjType* cacheType = nullptr;
};

struct ProcInfo;
struct Code {
    std::vector<Ins> ins;  // a kNoTarget instruction ends it
    std::vector<VRNode> vr;
    std::vector<uint32_t> tab;          // switch and pick tables, flattened
    std::vector<const DmString*> file;  // reserved
    uint32_t maxLocal = 0;
    bool defect = false;  // an operand shape the decoder does not model
};

// What an instruction takes from the operand stack and leaves there; false for an opcode no handler runs.
bool stackEffect(const Code& c, const Ins& i, int64_t& pops, int64_t& pushes);
// Puts a kNoOperands instruction in the place of each one a damaged body can reach with too few operands.
void checkStack(Code& c);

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
    ProcInfo* prevBody = nullptr;       // an earlier definition of the same proc on the same type
    std::unique_ptr<Code> code;         // decoded on first call
    const ProcInfo* renamed = nullptr;  // of a verb made by `new path(loc, name, desc)`: the proc at that path
    const DmString* desc = nullptr;     // and its own desc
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

class Program {
public:
    Program(Heap& heap, const dmb::Dmb& d);
    ~Program();
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;

    Heap& heap;
    const dmb::Dmb& dmb;

    std::vector<std::unique_ptr<TypeInfo>> types;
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
    // Own proc on type t, else up the parent chain. Null when none.
    ProcInfo* findProc(int type, const DmString* name) const;
    ProcInfo* findVerb(int type, const DmString* name) const;
    // What call(obj, "name") and hascall() reach: a verb by its name, then by its path leaf, then a proc the same way.
    ProcInfo* findCallable(int type, const DmString* name) const;
    // Next override above `from` for `..()`: the same name on the owner's parents.
    ProcInfo* parentProc(const ProcInfo* from) const;
    ProcInfo* globalProc(const DmString* name) const;
    int procForGlobal(uint32_t gid) const;
    const DmString* globalProcName(uint32_t gid) const;
    ProcInfo* worldNew() const { return worldNew_; }
    int typeCount() const { return static_cast<int>(types.size()); }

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
            *key, *ckey, *screen, *images, *color, *alpha, *group;
        const DmString* toText;  // `operator""`, or null when the world has none
    } nm{};

private:
    std::string procText(const ProcInfo& p, bool desc) const;
    std::unique_ptr<Code> decode(ProcInfo& p);
    std::map<std::tuple<uint32_t, const DmString*, const DmString*>, ProcInfo*> renamedBy_;
    std::unordered_map<const DmString*, ProcInfo*> globalProcs_;
    mutable std::unordered_map<uint32_t, const DmString*> gidNames_;
    ProcInfo* worldNew_ = nullptr;
    std::unordered_map<std::string, int> typeIdx_;
    mutable std::unordered_map<std::string_view, int> procIdx_;  // filled on first use
    ProcInfo* globalInit_ = nullptr;
    std::unordered_map<int, ProcInfo*> thunks_;
    std::vector<std::unique_ptr<ProcInfo>> thunkStore_;
    std::vector<std::unique_ptr<dmb::Proc>> thunkDmb_;
    void declareVars(int ord, TypeInfo& ti, const TypeInfo* parent);
    std::vector<std::string> sizedNames_;
    std::unordered_map<uint32_t, int> rscById_;
    std::unordered_map<std::string, int> rscByName_;
    std::unordered_map<uint32_t, uint32_t> refById_;  // resource id -> place in the world's resource table
    std::vector<int> mobEnum_;
};

}  // namespace within::vm
