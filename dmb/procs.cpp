// The proc table and the procs of the world.
#include <algorithm>
#include <unordered_set>

#include "loader.h"

namespace within::dmb {

namespace {
constexpr uint32_t kProcFlagWaitFor = 0x04;

bool isBuiltinLibType(const std::string& s) {
    static const char* t[] = {"sound",     "icon",      "matrix", "database", "regex",  "generator", "exception",
                              "dm_filter", "particles", "pixloc", "vector",   "callee", "alist"};
    for (auto* x : t)
        if (s == x) return true;
    return false;
}

// The procs the engine itself puts on those types.
bool isStdlibProcPath(const std::string& s) {
    static const char* t[] = {"/database/New",
                              "/database/proc/Close",
                              "/database/proc/Error",
                              "/database/proc/ErrorMsg",
                              "/database/proc/Open",
                              "/database/query/Close",
                              "/database/query/New",
                              "/database/query/Open",
                              "/database/query/proc/Add",
                              "/database/query/proc/Clear",
                              "/database/query/proc/Columns",
                              "/database/query/proc/Execute",
                              "/database/query/proc/GetColumn",
                              "/database/query/proc/GetRowData",
                              "/database/query/proc/NextRow",
                              "/database/query/proc/Reset",
                              "/database/query/proc/RowsAffected",
                              "/exception/New",
                              "/generator/New",
                              "/generator/proc/operator*",
                              "/generator/proc/operator*=",
                              "/generator/proc/operator+",
                              "/generator/proc/operator+=",
                              "/generator/proc/operator-",
                              "/generator/proc/operator-=",
                              "/generator/proc/operator/",
                              "/generator/proc/operator/=",
                              "/generator/proc/operator_turn",
                              "/generator/proc/Rand",
                              "/generator/proc/Turn",
                              "/icon/New",
                              "/icon/proc/Blend",
                              "/icon/proc/Crop",
                              "/icon/proc/DrawBox",
                              "/icon/proc/Flip",
                              "/icon/proc/GetPixel",
                              "/icon/proc/Height",
                              "/icon/proc/Icon",
                              "/icon/proc/IconStates",
                              "/icon/proc/Insert",
                              "/icon/proc/MapColors",
                              "/icon/proc/operator:=",
                              "/icon/proc/RscFile",
                              "/icon/proc/Scale",
                              "/icon/proc/SetIntensity",
                              "/icon/proc/Shift",
                              "/icon/proc/SwapColor",
                              "/icon/proc/Turn",
                              "/icon/proc/Width",
                              "/matrix/New",
                              "/matrix/proc/Add",
                              "/matrix/proc/Interpolate",
                              "/matrix/proc/Invert",
                              "/matrix/proc/Multiply",
                              "/matrix/proc/operator:=",
                              "/matrix/proc/Scale",
                              "/matrix/proc/Subtract",
                              "/matrix/proc/Translate",
                              "/matrix/proc/Turn",
                              "/regex/New",
                              "/regex/proc/Find",
                              "/regex/proc/Find_char",
                              "/regex/proc/Replace",
                              "/regex/proc/Replace_char",
                              "/sound/New",
                              "/sound/proc/operator:=",
                              "/sound/proc/RscFile"};
    for (auto* x : t)
        if (s == x) return true;
    return false;
}

}  // namespace

ProcRecord readProc(Reader& r, int version) {
    ProcRecord p;
    if (version > 0xdf) p.path = r.ref();
    p.name = r.ref();
    p.desc = r.ref();
    p.category = r.ref();
    p.head = r.u8(), p.src = r.u8();
    p.flagsAt = r.pos();
    p.flags = r.u8();
    if (p.flags & 0x80) {
        p.flags = r.u32();
        r.u8();
    }
    p.flagsLen = r.pos() - p.flagsAt;
    p.body = r.ref(), p.locals = r.ref(), p.args = r.ref();
    return p;
}

Dmb::List Dmb::list(uint32_t ord) const {
    List l{*this};
    if (ord == kNone || ord >= listOffsets.size()) return l;
    l.size = int(rd16(listOffsets[ord]));
    l.off = listOffsets[ord] + 2;
    return l;
}

bool Dmb::procBody(uint32_t proc, int* off, int* wordCount) const {
    if (proc == kNone || proc >= procAt_.size()) return false;
    Reader r(raw_, procAt_[proc], wide);
    const List body = list(readProc(r, header.version).body);
    if (body.size == 0) return false;
    *off = body.off;
    *wordCount = body.size;
    return true;
}

std::optional<std::pair<std::string, std::string>> Dmb::procByGlobalIndex(int gid) const {
    if (gid < 0 || size_t(gid) >= procAt_.size()) return std::nullopt;
    Reader r(raw_, procAt_[size_t(gid)], wide);
    const ProcRecord p = readProc(r, header.version);
    auto text = [&](uint32_t ref) { return ref == kNone ? std::string() : codeString(ref); };
    return std::make_pair(text(p.path), text(p.name));
}

// An argument list has four words for each argument: the types it takes, two bytes on how to fill it, its slot in the
// var table and one more.
void Loader::loadProcs() {
    std::unordered_set<std::string> engine;
    // A proc of the world: any but those of the types built into the engine. Where the world defines one of those
    // again, its own comes second.
    auto isWorldProc = [&](const std::string& path) {
        const size_t end = path.find('/', 1);
        if (end == std::string::npos || !isBuiltinLibType(path.substr(1, end - 1))) return true;
        return d.header.version >= 512 && !(isStdlibProcPath(path) && engine.insert(path).second);
    };
    for (size_t gid = 0; gid < d.procAt_.size(); gid++) {
        Reader r(d.raw_, d.procAt_[gid], d.wide);
        const ProcRecord rec = readProc(r, d.header.version);
        if (rec.path == kNone) continue;
        std::string path = d.codeString(rec.path);
        if (!isWorldProc(path)) continue;
        Proc p;
        p.gid = uint32_t(gid);
        p.pathRef = rec.path;
        p.nameRef = rec.name;
        p.path = std::move(path);
        if (rec.name != kNone) p.name = d.codeString(rec.name);
        p.wordBytes = d.listWordBytes();
        p.descFlags = rec.flags;
        p.noWaitFor = !(rec.flags & kProcFlagWaitFor);
        if (const Dmb::List body = d.list(rec.body); body.off) {
            p.offset = body.off;
            p.bcOff = size_t(body.off);
            p.bcLen = body.bytes().size();
        }
        const Dmb::List locals = d.list(rec.locals), args = d.list(rec.args);
        p.locals.resize(size_t(locals.size));
        for (int i = 0; i < locals.size; i++) p.locals[size_t(i)] = locals[i];
        p.argsKnown = args.off != 0 && args.size % 4 == 0;
        if (p.argsKnown) {
            p.args.resize(size_t(args.size / 4));
            for (int i = 0; i < args.size / 4; i++) p.args[size_t(i)] = args[i * 4 + 2];
        }
        d.procs.push_back(std::move(p));
    }
}

std::string Dmb::varInitName(uint32_t slot) const {
    return slot < varInits.size() ? varInits[slot].name : std::string();
}

std::string Dmb::procSetting(int gid, bool desc) const {
    if (gid < 0 || size_t(gid) >= procAt_.size()) return {};
    Reader r(raw_, procAt_[size_t(gid)], wide);
    const ProcRecord p = readProc(r, header.version);
    const uint32_t ref = desc ? p.desc : p.category;
    return ref == kNone ? std::string() : codeString(ref);
}

std::vector<std::string> Dmb::procArgNames(const Proc& p) const {
    std::vector<std::string> out;
    if (!p.argsKnown || p.args.empty()) return out;
    out.resize(p.args.size());
    for (size_t i = 0; i < p.args.size(); i++)
        if (p.args[i] < varInits.size()) out[i] = varInits[p.args[i]].name;
    return out;
}

}  // namespace within::dmb
