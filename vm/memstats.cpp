// Memory accounting for within_vmrun -stats: who owns the resident bytes, checked against the process's own
// numbers. Walks the heap once at the end of a run; nothing here is on the interpreter's path.
#include <malloc.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "icon.h"
#include "interp.h"
#include "memstats.h"

namespace within::vm {

namespace {

constexpr double kMb = 1024.0 * 1024.0;
template <class N>
double mb(N bytes) {
    return double(bytes) / kMb;
}

struct Row {
    std::string name;
    size_t count;
    size_t bytes;
    bool malloced;  // counted against malloc's in-use total (false: file-backed or already inside another row)
    std::string note;
};

struct Report {
    std::vector<Row> rows;
    void add(std::string name, size_t count, size_t bytes, bool malloced = true, std::string note = {}) {
        rows.push_back({std::move(name), count, bytes, malloced, std::move(note)});
    }
};

long statusKb(const char* key) {
    std::ifstream f("/proc/self/status");
    std::string line;
    size_t n = std::strlen(key);
    while (std::getline(f, line))
        if (line.compare(0, n, key) == 0) return std::atol(line.c_str() + n);
    return 0;
}

// Pages of a file this process has mapped in (the RSS they cost), summed over its mappings: /proc/self/smaps.
size_t mappedRss(const std::string& suffix) {
    std::ifstream f("/proc/self/smaps");
    std::string line;
    bool match = false;
    size_t kb = 0;
    while (std::getline(f, line)) {
        if (line.size() > 8 && std::isxdigit(static_cast<unsigned char>(line[0])) &&
            line.find('-') != std::string::npos && line.find(' ') != std::string::npos &&
            line.find("kB") == std::string::npos) {
            match =
                line.size() >= suffix.size() && line.compare(line.size() - suffix.size(), suffix.size(), suffix) == 0;
        } else if (match && line.compare(0, 4, "Rss:") == 0) {
            kb += std::strtoul(line.c_str() + 4, nullptr, 10);
        }
    }
    return kb * 1024;
}

const char* kindName(Tag t) {
    switch (t) {
        case Tag::Turf: return "turf";
        case Tag::Obj: return "obj";
        case Tag::Mob: return "mob";
        case Tag::Area: return "area";
        case Tag::Client: return "client";
        case Tag::World: return "world";
        default: return "datum";
    }
}

size_t cellBytes(const icon::Cell& c) { return sizeof(icon::Cell) + 32 + c.heapBytes(); }

}  // namespace

size_t mallocInUse() {
    struct mallinfo2 mi = mallinfo2();
    return mi.uordblks + mi.hblkhd;
}

void Interp::memoryReport(FILE* out, const MemPhases& ph) {
    Report rep;
    const Tag kinds[] = {Tag::Datum, Tag::Obj, Tag::Mob, Tag::Turf, Tag::World, Tag::Area, Tag::Client};

    // ---- datums, by kind and by type ----
    struct TypeStat {
        size_t n = 0, bag = 0;
    };
    std::unordered_map<const ObjType*, TypeStat> perType;
    struct VarStat {
        size_t written = 0, same = 0, emptyList = 0, fullList = 0;
    };
    struct PairHash {
        size_t operator()(const std::pair<const ObjType*, uint16_t>& p) const {
            return std::hash<const void*>()(p.first) * 31 + p.second;
        }
    };
    std::unordered_map<std::pair<const ObjType*, uint16_t>, VarStat, PairHash> perVar;
    size_t bagHist[6] = {}, bagHistBytes[6] = {};
    size_t idTables = 0;
    size_t bagSlack = 0, pendingLists = 0, pooledBags = 0;
    size_t capUsed[17] = {}, capCount[17] = {};
    for (Tag k : kinds) {
        if (!heap.hasTable(k)) continue;
        IdTable& t = heap.table(k);
        idTables += t.bytes();
        size_t n = 0, bag = 0;
        for (uint32_t id = 0; id < t.bound(); ++id) {
            HeapObject* o = t.get(id);
            if (!o) continue;
            auto* d = static_cast<Datum*>(o);
            ++n;
            size_t b = d->bagBytes();
            if (d->bagCapacity() <= 16) pooledBags += b, capUsed[d->bagCapacity()] += b, ++capCount[d->bagCapacity()];
            bag += b;
            bagSlack += size_t(d->bagCapacity() - d->writtenVars()) * (sizeof(Value) + 2);
            TypeStat& ts = perType[d->type()];
            ++ts.n;
            ts.bag += b;
            unsigned w = d->writtenVars();
            int h = w == 0 ? 0 : w <= 2 ? 1 : w <= 4 ? 2 : w <= 8 ? 3 : w <= 16 ? 4 : 5;
            ++bagHist[h];
            bagHistBytes[h] += b;
            for (unsigned i = 0; i < w; ++i) {
                uint16_t sl = d->writtenSlot(uint16_t(i));
                VarStat& vs = perVar[{d->type(), sl}];
                const Value& v = d->writtenValue(uint16_t(i));
                ++vs.written;
                if (sl < d->type()->slotCount() && v.bits() == d->type()->defaultAt(sl).bits()) ++vs.same;
                if (Datum::isPendingList(v.bits())) {
                    ++pendingLists;
                    ++vs.emptyList;
                } else if (v.isList() && v.list()->size() == 0)
                    ++vs.emptyList;
                else if (v.isList())
                    ++vs.fullList;
            }
        }
        if (!n && !heap.datumPoolBytes(k)) continue;
        rep.add(std::string("datums: ") + kindName(k) + " headers", n, heap.datumPoolBytes(k), true,
                "pool " + std::to_string(heap.datumBlockSize(k)) + " B/block, " +
                    std::to_string((heap.datumPoolBytes(k) - n * heap.datumBlockSize(k)) / 1024) + " KB free blocks");
        rep.add(std::string("datums: ") + kindName(k) + " var bags", n, bag);
    }
    rep.add("datum id tables", 0, idTables);
    rep.add("datum var bag pools: blocks not in use", 0,
            Datum::bagPoolBytes() > pooledBags ? Datum::bagPoolBytes() - pooledBags : 0);
    for (uint16_t c = 1; c <= 16; ++c)
        if (Datum::bagPoolBytes(c) > 1 << 20)
            rep.add("  bag pool, capacity " + std::to_string(c), capCount[c], Datum::bagPoolBytes(c), true,
                    std::to_string((Datum::bagPoolBytes(c) - capUsed[c]) >> 20) + " MB of it not in use");
    rep.add("lists not yet made (id taken, no object)", pendingLists, 0, true,
            "var holds an empty list until first read");

    // ---- lists ----
    {
        IdTable& t = heap.table(Tag::List);
        size_t n = 0, elems = 0, assoc = 0, assocN = 0, views = 0, elemCount = 0, elemSlack = 0, empty = 0;
        size_t hist[6] = {}, histBytes[6] = {};
        for (uint32_t id = 0; id < t.bound(); ++id) {
            auto* l = static_cast<List*>(t.get(id));
            if (!l) continue;
            ++n;
            size_t e = l->elementBytes(), a = l->assocBytes();
            elems += e;
            assoc += a;
            assocN += l->hasAssoc();
            views += l->role() != List::kPlain;
            elemCount += l->size();
            elemSlack += size_t(l->capacity() - l->size()) * 8;
            empty += l->size() == 0 && !l->hasAssoc();
            uint32_t s = l->size();
            int h = s == 0 ? 0 : s <= 4 ? 1 : s <= 16 ? 2 : s <= 256 ? 3 : s <= 4096 ? 4 : 5;
            ++hist[h];
            histBytes[h] += e + a;
        }
        rep.add("lists headers", n, heap.listPoolBytes(), true,
                std::to_string(sizeof(List)) + " B/block; " + std::to_string(empty) + " empty, " +
                    std::to_string(views) + " views");
        rep.add("lists elements", elemCount, elems, true, std::to_string(elemSlack / 1024) + " KB unused capacity");
        rep.add("lists assoc tables", assocN, assoc);
        rep.add("list id table", 0, t.bytes());
        std::fprintf(out, "  lists by length (0,<=4,<=16,<=256,<=4096,more): ");
        for (int i = 0; i < 6; ++i) std::fprintf(out, "%zu/%.1fMB ", hist[i], mb(histBytes[i]));
        std::fprintf(out, "\n");
    }

    // ---- strings ----
    {
        size_t pinned = 0, dyn = 0, pinnedB = 0, dynB = 0;
        heap.strings().forEach([&](const DmString& s) {
            size_t b = malloc_usable_size(const_cast<DmString*>(&s)) + 8;
            if (s.pinned()) {
                ++pinned;
                pinnedB += b;
            } else {
                ++dyn;
                dynB += b;
            }
        });
        rep.add("strings pinned (.dmb + engine)", pinned, pinnedB);
        rep.add("strings dynamic (interned at run time)", dyn, dynB);
        rep.add("string hash table + id table", 0, heap.strings().tableBytes() + heap.stringIdBytes());
    }

    // ---- icons ----
    {
        std::unordered_set<const icon::Cell*> seen;
        std::unordered_set<const icon::Data*> seenData;  // equal derived sheets share one Data
        size_t nCells = 0, bytes = 0, refs = 0, refBytes = 0;
        auto walk = [&](const icon::Data& d, size_t& nHere, size_t& bytesHere, size_t& refHere) {
            bytesHere += 56;  // the map node
            if (!seenData.insert(&d).second) return;
            bytesHere +=
                sizeof(icon::Data) + 48 + d.states.capacity() * sizeof(icon::State);  // Data and its control block
            for (const icon::State& s : d.states) {
                bytesHere += (s.name.capacity() > 15 ? s.name.capacity() + 9 : 0) + s.delays.capacity() * 4 +
                             s.hotspot.capacity() * 4 + s.cells.capacity() * sizeof(icon::CellPtr);
                for (const icon::CellPtr& c : s.cells) {
                    ++refs;
                    refBytes += cellBytes(*c);
                    refHere += cellBytes(*c);
                    if (seen.insert(c.get()).second) {
                        ++nHere;
                        bytesHere += cellBytes(*c);
                    }
                }
            }
        };
        size_t fN = 0, fB = 0, fR = 0, dN = 0, dB = 0, dR = 0, cN = 0, cB = 0, cR = 0;
        for (auto& [k, v] : iconFiles) walk(*v, fN, fB, fR);
        for (auto& [k, v] : iconCache) walk(*v, cN, cB, cR);
        for (auto& [k, v] : iconData) walk(*v, dN, dB, dR);
        (void)nCells;
        (void)bytes;
        rep.add(
            "icons: parsed .dmi files (iconFiles)", iconFiles.size(), fB, true,
            std::to_string(fN) + " cells; cap 192 MB, iconFilesBytes " + std::to_string(iconFilesBytes >> 20) + " MB");
        rep.add("icons: derived (iconCache)", iconCache.size(), cB, true,
                std::to_string(cN) + " cells not shared with files");
        rep.add("icons: /icon datums (iconData)", iconData.size(), dB, true,
                std::to_string(dN) + " cells not shared above");
        rep.add("icons: iconCacheByKey index", iconCacheByKey.size(), iconCacheByKey.size() * 64);
        rep.add("icons: operation memo (iconOpMemo)", iconOpMemo.size(),
                iconOpMemo.size() * 64 + iconOpMemo.bucket_count() * 8);
        std::fprintf(out, "  icon cell references: %zu, %.1f MB if none were shared; %.1f MB distinct\n", refs,
                     mb(refBytes), mb(fB + cB + dB));
    }

    // ---- program / dmb ----
    {
        size_t procs = 0, decoded = 0, codeBytes = 0, thunks = 0;
        for (auto& p : prog.procs) {
            ++procs;
            if (!p->code) continue;
            ++decoded;
            codeBytes += p->code->ins.capacity() * sizeof(Ins) + p->code->vr.capacity() * sizeof(VRNode) +
                         p->code->tab.capacity() * 4 + sizeof(Code) + 64;
        }
        {
            size_t ot = 0, plan = 0, maps = 0, strs = 0, slots = 0;
            for (auto& t : prog.types) {
                ot += t->ot ? t->ot->bytes() : 0;
                slots += t->ot ? t->ot->slotCount() : 0;
                plan += t->plan.capacity() * sizeof(InitStep);
                maps +=
                    (t->procs.size() + t->verbs.size()) * 40 + (t->procs.bucket_count() + t->verbs.bucket_count()) * 8;
                strs += t->path.capacity();
            }
            rep.add("  of which: type var slots (defaults, keys)", prog.types.size(), ot, false,
                    std::to_string(slots) + " slots in all; inside 'program tables'");
            rep.add("  of which: type init plans", 0, plan, false, "inside 'program tables'");
            rep.add("  of which: type proc/verb maps", 0, maps, false, "inside 'program tables'");
            size_t pi = 0;
            for (auto& p : prog.procs) pi += sizeof(ProcInfo) + p->path.capacity() + p->typePath.capacity();
            rep.add("  of which: ProcInfo records", prog.procs.size(), pi, false, "inside 'program tables'");
        }
        rep.add("decoded proc code (Ins, var-refs)", decoded, codeBytes, true, std::to_string(procs) + " procs total");
        (void)thunks;
        size_t pinnedB = 0;
        heap.strings().forEach([&](const DmString& s) {
            if (s.pinned()) pinnedB += malloc_usable_size(const_cast<DmString*>(&s)) + 8;
        });
        size_t progDelta = ph.afterProgram > ph.afterLoad ? ph.afterProgram - ph.afterLoad : 0;
        size_t netBytes = progDelta > pinnedB + heap.stringIdBytes() ? progDelta - pinnedB - heap.stringIdBytes() : 0;
        {
            const dmb::Dmb& d = prog.dmb;
            auto sh = [](const std::string& s) { return s.capacity() > 15 ? s.capacity() + 1 : size_t(0); };
            auto varsBytes = [&](const std::vector<dmb::TypeVar>& v) {
                size_t n = v.capacity() * sizeof(dmb::TypeVar);
                for (const auto& x : v) n += sh(x.name) + sh(x.str);
                return n;
            };
            size_t procBytes = d.procs.capacity() * sizeof(dmb::Proc);
            for (const auto& p : d.procs)
                procBytes += sh(p.name) + sh(p.path) + p.args.capacity() * 4 + p.locals.capacity() * 4;
            size_t appr = d.appearances.capacity() * sizeof(dmb::Appearance);
            for (const auto& a : d.appearances) {
                appr +=
                    sh(a.path) + sh(a.name) + sh(a.iconState) + sh(a.color) + a.vars.capacity() * sizeof(dmb::ApprVar);
                for (const auto& v : a.vars) appr += sh(v.name) + sh(v.str);
            }
            size_t protos = d.map.protos.capacity() * sizeof(dmb::MapPopEntry);
            for (const auto& p : d.map.protos) protos += varsBytes(p.overrideVars);
            rep.add("  dmb: var-init entries (varInits)", d.varInits.size(), varsBytes(d.varInits), false,
                    "inside the loader row");
            rep.add("  dmb: procs", d.procs.size(), procBytes, false, "inside the loader row");
            rep.add("  dmb: appearances", d.appearances.size(), appr, false, "inside the loader row");
            rep.add("  dmb: map tiles", d.map.tiles.size(), d.map.tiles.capacity() * sizeof(dmb::Tile), false,
                    "inside the loader row");
            rep.add("  dmb: map placements + prototypes", d.map.placements.size(),
                    d.map.placements.capacity() * sizeof(dmb::Placement) + protos, false, "inside the loader row");
            rep.add("  dmb: string records, types", d.codeRecords.size(),
                    d.codeRecords.capacity() * sizeof(dmb::StrRec) + d.types.capacity() * sizeof(dmb::Type), false,
                    "inside the loader row");
        }
        {
            // The map cells the loader read are freed once the world is built.
            const dmb::Map& m = prog.dmb.map;
            size_t freed = m.tiles.empty() ? size_t(m.maxX) * size_t(m.maxY) * size_t(m.maxZ) * sizeof(dmb::Tile) : 0;
            size_t loaded = ph.afterLoad - ph.start;
            rep.add("dmb loader tables (std::vector/std::string)", 0, loaded > freed ? loaded - freed : 0, true,
                    "malloc in use right after Dmb::load, less the map cells freed at world init");
        }
        rep.add("program tables (types, procs, maps, defaults)", prog.types.size(), netBytes, true,
                "malloc in use after Program ctor, less the pinned strings it interned");
        size_t rawRes = mappedRss(".dmb");
        rep.add(".dmb image mapped, resident pages", 0, rawRes, false,
                std::to_string(prog.dmb.raw().size() >> 20) + " MB file");
        if (prog.rsc) {
            auto m = prog.rsc->mapped();
            rep.add(".rsc image mapped, resident pages", prog.rsc->resources.size(), mappedRss(".rsc"), false,
                    std::to_string(m.size() >> 20) + " MB file");
        }
    }

    // ---- world / scheduler ----
    {
        rep.add("map grid + area table", grid_.size(), grid_.capacity() * 8 + areas_.capacity() * 8);
        rep.add("tag table", tags_.size(), tags_.size() * 56 + 64);
        {
            size_t vi = visIndex_.size() * 48 + visIndex_.bucket_count() * 8;
            for (auto& kv : visIndex_) vi += kv.second.capacity() * sizeof(List*);
            rep.add(
                "vis_contents holder tables", visHolders_.size(),
                visHolders_.size() * 32 + visHolders_.bucket_count() * 8 + visDirty_.capacity() * sizeof(List*) + vi);
        }
        rep.add("area contents views", areaViews_.size(), areaViews_.size() * 56);
        rep.add("globals", globals.size(), globals.capacity() * sizeof(Value));
        size_t live = 0, frames = 0, frameBytes = 0, owned = 0, sleepingTasks = 0, enumBytes = 0;
        for (auto& t : tasks_) {
            if (t->finished) continue;
            ++live;
            for (Frame* f = t->top; f; f = f->caller) {
                ++frames;
                frameBytes += f->blockWords * 8 + 16;
                if (f->stackOwned) owned += malloc_usable_size(f->stack) + 8;
                if (f->enums)
                    for (auto& e : *f->enums) enumBytes += e.items.capacity() * sizeof(Value) + sizeof(Enum);
            }
        }
        for (auto& [w, v] : sleeping_) sleepingTasks += v.size();
        size_t pool = 0, pooled = 0;
        for (size_t w = 0; w < framePool_.size(); ++w) {
            pooled += framePool_[w].size();
            pool += framePool_[w].size() * (w * 8 + 16);
        }
        rep.add("task records", tasks_.size(), tasks_.size() * (sizeof(Task) + 64), true,
                std::to_string(live) + " unfinished, " + std::to_string(sleepingTasks) + " sleeping");
        rep.add("suspended/running frames", frames, frameBytes + owned + enumBytes);
        rep.add("pooled free frames", pooled, pool);
        rep.add("scheduler queues", sleeping_.size(), sleeping_.size() * 80 + sleepingTasks * 8 + ready_.size() * 8);
        rep.add("savefiles/regexes/generators/walks",
                regexes.size() + savefiles.size() + generators.size() + walkLoops.size(),
                (regexes.size() + savefiles.size() + generators.size() + walkLoops.size()) * 128);
    }

    // ---- print ----
    struct mallinfo2 mi = mallinfo2();
    const double rss = double(statusKb("VmRSS:")), anon = double(statusKb("RssAnon:")),
                 file = double(statusKb("RssFile:")), shm = double(statusKb("RssShmem:"));
    std::fprintf(out, "\n=== memory by owner ===\n");
    std::fprintf(out, "%-52s %12s %10s  %s\n", "owner", "count", "MB", "note");
    size_t malloced = 0, mapped = 0;
    for (const Row& r : rep.rows) {
        std::fprintf(out, "%-52s %12zu %10.1f  %s%s\n", r.name.c_str(), r.count, mb(r.bytes),
                     (r.malloced || r.name[0] == ' ') ? "" : "[file-backed] ", r.note.c_str());
        if (r.name[0] != ' ') (r.malloced ? malloced : mapped) += r.bytes;
    }
    std::fprintf(out, "datum var bags by written vars (0,<=2,<=4,<=8,<=16,more):");
    for (int i = 0; i < 6; ++i) std::fprintf(out, " %zu/%.1fMB", bagHist[i], mb(bagHistBytes[i]));
    std::fprintf(out, "; unused bag capacity %.1f MB\n", mb(bagSlack));
    std::vector<std::pair<const ObjType*, TypeStat>> types(perType.begin(), perType.end());
    std::sort(types.begin(), types.end(),
              [](auto& a, auto& b) { return a.second.bag + a.second.n * 64 > b.second.bag + b.second.n * 64; });
    std::fprintf(out, "top datum types by instance count and bag bytes:\n");
    for (size_t i = 0; i < types.size() && i < 14; ++i) {
        std::string name = "?";
        for (auto& ti : prog.types)
            if (ti->ot.get() == types[i].first) name = ti->path;
        std::fprintf(out, "  %-44s %9zu  bags %7.1f MB (%.0f B each)\n", name.c_str(), types[i].second.n,
                     mb(types[i].second.bag), double(types[i].second.bag) / double(types[i].second.n));
    }
    {
        std::vector<std::pair<std::pair<const ObjType*, uint16_t>, VarStat>> vars(perVar.begin(), perVar.end());
        std::sort(vars.begin(), vars.end(), [](auto& a, auto& b) { return a.second.written > b.second.written; });
        std::fprintf(out,
                     "most-written vars (type var: written, equal to the type default, empty list, non-empty list):\n");
        for (size_t i = 0; i < vars.size() && i < 40; ++i) {
            std::string name = "?";
            for (auto& ti : prog.types)
                if (ti->ot.get() == vars[i].first.first) name = ti->path;
            const DmString* vn = vars[i].first.first->nameAt(vars[i].first.second);
            std::fprintf(out, "  %-36s %-22s %9zu %9zu %9zu %9zu\n", name.c_str(), vn ? vn->cstr() : "?",
                         vars[i].second.written, vars[i].second.same, vars[i].second.emptyList,
                         vars[i].second.fullList);
        }
        size_t w = 0, s = 0, e = 0, fl = 0;
        for (auto& [k, v] : perVar) {
            w += v.written;
            s += v.same;
            e += v.emptyList;
            fl += v.fullList;
        }
        std::fprintf(
            out,
            "all written vars: %zu, equal to default %zu (%.1f MB at 10 B), empty lists %zu, non-empty lists %zu\n", w,
            s, mb(s * 10), e, fl);
    }
    size_t mallocTotal = mi.uordblks + mi.hblkhd;
    std::fprintf(out,
                 "malloc in use by phase: start %.1f, after Dmb::load %.1f, after Program %.1f, after world init %.1f, "
                 "now %.1f MB\n",
                 mb(ph.start), mb(ph.afterLoad), mb(ph.afterProgram), mb(ph.afterWorld), mb(mallocTotal));
    std::fprintf(out, "regex objects %zu sharing %zu compiled patterns\n", regexes.size(), regexCache.size());
    std::fprintf(out, "icon cells packed %llu times, unpacked %llu times\n", (unsigned long long)icon::Cell::packs,
                 (unsigned long long)icon::Cell::unpacks);
    std::fprintf(out,
                 "list compaction after world init: %zu empty lists made pending, %.1f MB of spare list capacity "
                 "trimmed; later passes: %zu, %.1f MB\n",
                 worldCompact.pending, mb(worldCompact.trimmedBytes), runCompact.pending, mb(runCompact.trimmedBytes));
    std::fprintf(out, "\n=== reconciliation ===\n");
    std::fprintf(out, "VmRSS %.1f MB = anon %.1f + file %.1f + shmem %.1f\n", rss / 1024.0, anon / 1024.0,
                 file / 1024.0, shm / 1024.0);
    std::fprintf(out,
                 "malloc: arena %.1f MB (in use %.1f, free in arena %.1f, keepcost %.1f), mmapped chunks %.1f MB\n",
                 mb(mi.arena), mb(mi.uordblks), mb(mi.fordblks), mb(mi.keepcost), mb(mi.hblkhd));
    std::fprintf(out, "owner rows: malloc-backed %.1f MB of malloc in use %.1f MB -> unattributed in use %.1f MB\n",
                 mb(malloced), mb(mallocTotal), (double(mallocTotal) - double(malloced)) / kMb);
    std::fprintf(out, "file-backed rows (resident pages of .dmb/.rsc) %.1f MB of RssFile %.1f MB\n", mb(mapped),
                 file / 1024.0);
    double known = double(malloced) + double(mapped);
    std::fprintf(out, "free memory malloc still holds (arena free + trim slack): %.1f MB\n", mb(mi.fordblks));
    std::fprintf(out,
                 "RSS not explained by owner rows: %.1f MB (unattributed malloc %.1f + malloc free %.1f + "
                 "non-heap/binary/libs %.1f)\n",
                 rss / 1024.0 - mb(known), (double(mallocTotal) - double(malloced)) / kMb, mb(mi.fordblks),
                 rss / 1024.0 - mb(mallocTotal) - mb(mi.fordblks) - mb(mapped));
}

}  // namespace within::vm
