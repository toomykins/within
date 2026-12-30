#include "dump.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "rsc.h"

namespace within::dmb {

namespace {
struct Out {
    std::string s;
    void f(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        char buf[512];
        va_list ap;
        va_start(ap, fmt);
        va_list ap2;
        va_copy(ap2, ap);
        int n = std::vsnprintf(buf, sizeof buf, fmt, ap);
        va_end(ap);
        if (n < 0) {
            va_end(ap2);
            return;
        }
        if (size_t(n) < sizeof buf) {
            s.append(buf, size_t(n));
        } else {
            std::string big(size_t(n) + 1, '\0');
            std::vsnprintf(big.data(), big.size(), fmt, ap2);
            s.append(big.data(), size_t(n));
        }
        va_end(ap2);
    }
};

std::string esc(const std::string& s) {
    std::string o;
    char b[8];
    for (unsigned char c : s) {
        if (c < 0x20 || c >= 0x7f || c == '\\' || c == '|') {
            std::snprintf(b, sizeof b, "\\x%02x", c);
            o += b;
        } else {
            o += char(c);
        }
    }
    return o;
}

std::string tvStr(const TypeVar& v) {
    Out o;
    uint32_t nb;
    std::memcpy(&nb, &v.num, 4);
    o.f("off=%d tag=%02x kind=%d nameref=%u raw=%08x num=%08x strref=%u typeord=%lld procord=%lld res=%lld | %s | %s",
        v.offset, v.tag, int(v.kind), v.nameRef, v.rawVal, nb, v.strRef, (long long)v.typeOrd, (long long)v.procOrd,
        (long long)v.resIdx, esc(v.name).c_str(), esc(v.str).c_str());
    return o.s;
}

std::string apprStr(const Appearance& a) {
    Out o;
    uint32_t lb;
    std::memcpy(&lb, &a.layer, 4);
    o.f("kind=%d has=%d icon=%u mtw=%d mth=%d iconref=%u flags=%d layer=%08x iconidx=%u dir=%d af=%d mo=%d mp=%x "
        "cm=%zu tm=%zu "
        "nv=%zu | %s | %s | %s | %s | %s",
        a.kind, a.hasAppearance, a.iconStateRef, a.maptextW, a.maptextH, a.iconRef, a.flags, lb, a.iconResIndex, a.dir,
        a.appearanceFlags, a.mouseOpacityBits, a.mouseProcBits, a.colorMatrix.size(), a.transform.size(), a.vars.size(),
        esc(a.path).c_str(), esc(a.name).c_str(), esc(a.iconState).c_str(), esc(a.color).c_str(),
        esc(a.suffix).c_str());
    return o.s;
}

void verbLine(Out& o, const std::string& pre, const VerbInfo& v) {
    o.f("%s wire=%u name=%s path=%s cat=%s head=%02x src=%02x flags=", pre.c_str(), v.wireId, esc(v.name).c_str(),
        esc(v.path).c_str(), esc(v.category).c_str(), v.head, v.src);
    for (uint8_t b : v.flags) o.f("%02x", b);
    o.f(" args=%zu", v.args.size());
    for (const ArgSpec& a : v.args) o.f(" %x:%02x:%02x", a.typeMask, a.filter, a.filterKind);
    o.f("\n");
}

uint32_t fnv(std::span<const uint8_t> b) {
    uint32_t h = 2166136261u;
    for (uint8_t c : b) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}
}  // namespace

std::string dumpRsc(std::span<const uint8_t> sp) {
    Out o;
    RscArchive ar = parseRscArchive(sp);
    const char* es = ar.error == RscError::None ? "none" : ar.error == RscError::Short ? "short" : "bad";
    o.f("RSC\narchive n=%zu err=%s\n", ar.records.size(), es);
    for (size_t i = 0; i < ar.records.size(); i++) {
        auto& r = ar.records[i];
        o.f("A %zu id=%08x name=%s kind=%d flags=%d off=%zu len=%zu mt=%u mt2=%u fnv=%08x\n", i, r.id,
            esc(r.name).c_str(), r.kind, r.flags, r.offset, r.length, r.mtime, r.mtime2,
            fnv(sp.subspan(r.offset, r.length)));
    }
    std::string err;
    auto w = Rsc::parse(sp, &err);
    if (!w) {
        o.f("wrapper err\n");
        return o.s;
    }
    o.f("wrapper buildsig=%08x ts1=%u ts2=%u n=%zu\n", w->buildSig, w->timestamp1, w->timestamp2, w->resources.size());
    for (auto& r : w->resources)
        o.f("W %d resid=%08x name=%s kind=%s off=%zu len=%zu\n", r.ordinal, r.resId, esc(r.name).c_str(),
            r.kind.c_str(), r.offset, r.length);
    return o.s;
}

namespace {
void dumpTables(Out& o, const Dmb& d) {
    o.f("varinits %zu\n", d.varInits.size());
    for (size_t i = 0; i < d.varInits.size(); i++) o.f("VI %zu %s\n", i, tvStr(d.varInits[i]).c_str());
    o.f("listtable %zu\n", d.listOffsets.size());
    for (size_t i = 0; i < d.listOffsets.size(); i++) o.f("LT %zu %d\n", i, d.listOffsets[i]);
    for (size_t i = 0; i < d.types.size(); i++) {
        auto vi = d.typeVarInits(int(i));
        if (!vi.empty()) {
            o.f("TVI %zu", i);
            for (const TypeVar* v : vi) o.f(" %d", v->offset);
            o.f("\n");
        }
        auto ds = d.typeVarDecls(int(i));
        if (!ds.empty()) {
            o.f("TVD %zu", i);
            for (const VarDecl& v : ds) o.f(" %d:%d:%s", v.slot, v.flags, esc(v.name).c_str());
            o.f("\n");
        }
        for (const TypeVar& v : d.typeConstOverrides(int(i))) o.f("CO %zu %s\n", i, tvStr(v).c_str());
    }
    int nt = 0;
    for (size_t i = 0; i < d.types.size(); i++) {
        int off, wc;
        if (d.initThunk(int(i), &off, &wc)) {
            o.f("IT %zu %d %d\n", i, off, wc);
            nt++;
        }
    }
    o.f("thunks %d\n", nt);
    {
        int off = 0, wc = 0;
        bool ok = d.globalInit(&off, &wc);
        o.f("globalinit %d %d %d\n", ok, off, wc);
    }
    const auto& gl = d.globalSlotsUsedAsList();
    o.f("globallist %zu", gl.size());
    for (int k : gl) o.f(" %d", k);
    o.f("\n");

    for (int i = 0, off, wc; d.argExpr(i, &off, &wc); i++) o.f("AE %d %d %d\n", i, off, wc);

    o.f("appr %zu\n", d.appearances.size());
    for (size_t i = 0; i < d.appearances.size(); i++) {
        const Appearance& a = d.appearances[i];
        o.f("AP %zu %s\n", i, apprStr(a).c_str());
        for (const ApprVar& v : a.vars) {
            uint32_t nb;
            std::memcpy(&nb, &v.num, 4);
            o.f("AV %zu %s %d %08x %s\n", i, esc(v.name).c_str(), v.tag, nb, esc(v.str).c_str());
        }
    }

    const Map& m = d.map;
    {
        uint64_t h = 14695981039346656037ull;
        auto put = [&](uint32_t v) {
            for (int k = 0; k < 32; k += 8) {
                h ^= uint8_t(v >> k);
                h *= 1099511628211ull;
            }
        };
        for (const Tile& t : m.tiles) put(t.turfPop), put(t.areaPop);
        o.f("map %d %d %d tiles=%zu hash=%016llx\n", m.maxX, m.maxY, m.maxZ, m.tiles.size(), (unsigned long long)h);
    }
    for (const auto& [cell, list] : m.turfStacks) {
        o.f("TS %u %u", cell, list);
        for (uint32_t pop : d.turfsUnder(list)) o.f(" %u", pop);
        o.f("\n");
    }
    o.f("protos %zu\n", m.protos.size());
    for (size_t i = 0; i < m.protos.size(); i++) {
        const MapPopEntry& p = m.protos[i];
        o.f("MP %zu tag=%02x ord=%u global=%d ref=%u ovr=%d nvars=%zu thunk=%d:%d\n", i, p.tag, p.typeOrd, p.global,
            p.overrideRef, p.isOverride, p.overrideVars.size(), p.thunkOff, p.thunkWc);
        for (const TypeVar& v : p.overrideVars) o.f("MPV %zu %s\n", i, tvStr(v).c_str());
    }
    o.f("placements %zu\n", m.placements.size());
    for (size_t i = 0; i < m.placements.size(); i++) {
        const Placement& p = m.placements[i];
        o.f("PL %zu x=%d y=%d z=%d ref=%u ord=%d\n", i, p.x, p.y, p.z, p.typeRef, p.typeOrd);
    }

    o.f("trusted %d\n", d.typeTableTrusted());
    for (const char* n : {"Click", "DblClick", "MouseDown", "MouseUp", "MouseDrag", "MouseDrop", "MouseEntered",
                          "MouseExited", "MouseMove", "MouseWheel", "Login", "New", "Topic"})
        o.f("PO %s %d\n", n, d.hasProcOverride(n));
    for (const char* p : {"", "/", "/mob", "/obj", "/turf", "/area", "/atom", "/datum", "/client", "/world",
                          "/mob/living", "/nonexistent"}) {
        const Type* t = d.typeByPath(p);
        o.f("TBP %s %d\n", esc(p).c_str(), t ? t->offset : -1);
    }
    const auto& vb = d.verbsByOwnerType();
    std::vector<std::string> probe = {"/mob", "/obj", "/turf", "/area", "/atom", "/client", "/world", "/datum"};
    {
        int i = 0;
        for (const auto& kv : vb) {
            if (i++ >= 40) break;
            probe.push_back(kv.first);
        }
    }
    for (const std::string& p : probe) {
        auto vs = d.typeVerbInfo(p);
        o.f("TVINFO %s %zu\n", esc(p).c_str(), vs.size());
        for (const VerbInfo& v : vs) verbLine(o, "TV", v);
    }
    int nv = 0;
    for (const auto& kv : vb)
        for (const VerbInfo& v : kv.second) {
            if (nv >= 24) break;
            nv++;
            const VerbInfo* got = d.verbByWireId(v.wireId);
            if (got)
                verbLine(o, "VW " + std::to_string(v.wireId), *got);
            else
                o.f("VW %u none\n", v.wireId);
        }

    // small API surface: arg names, mob vision lookups, type-dir legality
    const int np = int(d.procs.size());
    for (int i = 0; i < 40 && i < np; i++) {
        o.f("PAN %d", i);
        for (const std::string& n : d.procArgNames(d.procs[size_t(i)])) o.f(" %s", esc(n).c_str());
        o.f("\n");
    }
    for (int ord : {0, 1, 2, 999999, -1}) {
        const MobVars* mv = d.mobVarsFor(ord);
        if (mv)
            o.f("MVF %d %u %u %u %d\n", ord, mv->sight, mv->seeInDark, mv->seeInvisible, mv->isLong);
        else
            o.f("MVF %d none\n", ord);
    }
    for (size_t i = 0; i < d.mobVars.size() && i < 6; i++) {
        const MobVars* mv = d.mobVarsFor(d.mobVars[i].typeOrdinal);
        o.f("MVF %d %u %u %u %d\n", d.mobVars[i].typeOrdinal, mv->sight, mv->seeInDark, mv->seeInvisible, mv->isLong);
    }
    o.f("LTD ");
    for (int b = 0; b < 256; b++) o.f("%d", legalTypeDir(uint8_t(b)));
    o.f("\n");
    o.f("VRB %d %d %d %d\n", isVarRefBaseTag(0xffcc), isVarRefBaseTag(0xfff1), isVarRefBaseTagWrite(0xfff0),
        isVarRefBaseTagWrite(0xffef));
}
}  // namespace

std::string dumpDmb(const Dmb& d, bool withInstrs) {
    Out o;
    o.f("DMB\n");
    o.f("hdr version=%d minver=%d minbuild=%d blobstart=%d shebang=%s\n", d.header.version, d.header.minVersion,
        d.header.minBuild, d.header.blobStart, esc(d.header.shebang).c_str());
    o.f("flags=%08x wide=%d loopoff=%d viewunset=%d movdesc=%08x\n", d.formatFlags, d.wide, d.loopChecksOff,
        d.worldViewUnset, d.movementDescriptor);
    o.f("grid %d %d %d\n", d.grid.maxX, d.grid.maxY, d.grid.maxZ);
    o.f("resrefs %zu\n", d.resourceRefs.size());
    for (auto& r : d.resourceRefs) o.f("R %08x %d\n", r.resId, r.kind);
    o.f("codestr %zu\n", d.codeStringsSize());
    for (size_t i = 0; i < d.codeStringsSize(); i++) o.f("C %zu %s\n", i, esc(d.codeStrings(i)).c_str());
    o.f("types %zu\n", d.types.size());
    for (size_t i = 0; i < d.types.size(); i++) {
        const Type& t = d.types[i];
        uint32_t lb;
        std::memcpy(&lb, &t.layer, 4);
        o.f("T %zu off=%d kind=%d path=%u parent=%u name=%u verb=%u proc=%u init=%u const=%u var=%u icon=%u "
            "dir=%d layer=%08x appr=%04x | %s | %s | %s\n",
            i, t.offset, t.kind, t.pathRef, t.parentRef, t.nameRef, t.verbList, t.procList, t.initThunk, t.constInit,
            t.varInit, t.iconStateRef, t.dir, lb, t.apprFlags, esc(d.typePath(t)).c_str(), esc(d.typeName(t)).c_str(),
            esc(d.typeIconState(t)).c_str());
    }
    o.f("procs %zu\n", d.procs.size());
    for (size_t i = 0; i < d.procs.size(); i++) {
        const Proc& p = d.procs[i];
        o.f("P %zu off=%d flags=%x pathref=%u nameref=%u argsknown=%d nowait=%d bclen=%zu | %s | %s\n", i, p.offset,
            p.descFlags, p.pathRef, p.nameRef, p.argsKnown, p.noWaitFor, p.bcLen, esc(p.path).c_str(),
            esc(p.name).c_str());
        o.f("A");
        for (uint32_t a : p.args) o.f(" %u", a);
        o.f("\nL");
        for (uint32_t a : p.locals) o.f(" %u", a);
        o.f("\n");
        if (!withInstrs) continue;
        scanWidth(d.bytecode(p), p.wordBytes, [&](const InstrView& in) {
            o.f("I %d %04x %s %d %d", in.pc, in.op, in.unknown ? "-" : mnemonic(in.op).c_str(), in.unknown,
                in.tentative);
            for (uint32_t x : in.operands) o.f(" %x", x);
            o.s += '\n';
            return true;
        });
    }
    o.f("globals %d\n", d.procCount());
    for (int gid = 0; gid < d.procCount(); gid++) {
        auto r = d.procByGlobalIndex(gid);
        o.f("G %d %s | %s\n", gid, esc(r->first).c_str(), esc(r->second).c_str());
    }
    {
        const WorldRecord& w = d.world;
        o.f("world name=%s status=%s version=%d view=%d vw=%d vh=%d fps=%d lag=%d icon=%dx%d hub=%s cmd=%s skin=%u "
            "init=%u mob=%u turf=%u area=%u mobpath=%s turfpath=%s areapath=%s\n",
            esc(w.name).c_str(), esc(w.status).c_str(), w.version, w.worldView, w.viewW, w.viewH, w.fps, w.tickLag,
            w.iconW, w.iconH, esc(w.hub).c_str(), esc(w.commandText).c_str(), w.skin, w.globalInit, w.mobOrd, w.turfOrd,
            w.areaOrd, esc(w.mobPath).c_str(), esc(w.turfPath).c_str(), esc(w.areaPath).c_str());
        o.f("mobvars %zu\n", d.mobVars.size());
        for (const MobVars& m : d.mobVars)
            o.f("M %d %u %u %u %d\n", m.typeOrdinal, m.sight, m.seeInDark, m.seeInvisible, m.isLong);
        const auto& en = d.mobEnum();
        o.f("mobenum %zu", en.size());
        for (int v : en) o.f(" %d", v);
        o.f("\n");
    }
    const auto& vb = d.verbsByOwnerType();
    o.f("verbs owners=%zu\n", vb.size());
    for (const auto& kv : vb) {
        std::vector<const VerbInfo*> vs;
        for (const auto& v : kv.second) vs.push_back(&v);
        std::sort(vs.begin(), vs.end(), [](const VerbInfo* a, const VerbInfo* b) {
            if (a->wireId != b->wireId) return a->wireId > b->wireId;
            return a->path < b->path;
        });
        for (const VerbInfo* v : vs) {
            o.f("V %s | wire=%u name=%s path=%s cat=%s head=%02x src=%02x flags=", esc(kv.first).c_str(), v->wireId,
                esc(v->name).c_str(), esc(v->path).c_str(), esc(v->category).c_str(), v->head, v->src);
            for (uint8_t b : v->flags) o.f("%02x", b);
            o.f(" args=%zu", v->args.size());
            for (const ArgSpec& a : v->args) o.f(" %x:%02x:%02x", a.typeMask, a.filter, a.filterKind);
            o.f("\n");
        }
    }
    dumpTables(o, d);
    return o.s;
}

}  // namespace within::dmb
