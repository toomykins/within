#include "memcap.h"

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "core/atom.h"
#include "interp.h"

namespace within::vm {

std::atomic<bool> gMemCapTripped{false};

namespace {

constexpr int kExitCode = 70;
constexpr int kGraceSeconds = 2;

std::atomic<uint64_t> gTripRss{0};
uint64_t gLimit = 0;
Interp* (*gInterp)() = nullptr;

uint64_t kbFrom(const char* file, const char* key) {
    std::ifstream f(file);
    std::string line;
    size_t n = std::strlen(key);
    while (std::getline(f, line))
        if (line.compare(0, n, key) == 0) return std::strtoull(line.c_str() + n, nullptr, 10);
    return 0;
}

std::string mib(uint64_t bytes) { return std::to_string(bytes >> 20) + " MiB"; }

struct Owner {
    std::string name;
    uint64_t bytes;
    std::string detail;
};

uint64_t cellBytes(const icon::Data& d, std::unordered_set<const icon::Cell*>& seen) {
    uint64_t n = 0;
    for (const icon::State& s : d.states)
        for (const icon::CellPtr& c : s.cells)
            if (c && seen.insert(c.get()).second) n += c->heapBytes();
    return n;
}

}  // namespace

bool parseMemLimit(const std::string& specIn, uint64_t& bytes, std::string& err) {
    std::string spec = specIn;
    while (!spec.empty() && spec.back() == ' ') spec.pop_back();
    if (spec == "off" || spec == "0") {
        bytes = 0;
        return true;
    }
    if (spec == "auto" || spec.empty()) {
        bytes = memTotalBytes() / 10 * 7;
        return true;
    }
    char* end = nullptr;
    double v = std::strtod(spec.c_str(), &end);
    if (end == spec.c_str() || v < 0) {
        err = "-memlimit: cannot read \"" + spec + "\" (auto, off, NN%, or a size like 8GiB)";
        return false;
    }
    std::string unit(end);
    for (char& c : unit) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (unit == "%") {
        bytes = static_cast<uint64_t>(double(memTotalBytes()) * v / 100.0);
        return true;
    }
    uint64_t mul = 0;
    if (unit.empty() || unit == "b")
        mul = 1;
    else if (unit == "k" || unit == "kb" || unit == "kib")
        mul = 1ull << 10;
    else if (unit == "m" || unit == "mb" || unit == "mib")
        mul = 1ull << 20;
    else if (unit == "g" || unit == "gb" || unit == "gib")
        mul = 1ull << 30;
    else if (unit == "t" || unit == "tb" || unit == "tib")
        mul = 1ull << 40;
    if (!mul) {
        err = "-memlimit: unknown unit \"" + std::string(end) + "\" in \"" + spec + "\"";
        return false;
    }
    bytes = static_cast<uint64_t>(v * double(mul));
    return true;
}

uint64_t memTotalBytes() { return kbFrom("/proc/meminfo", "MemTotal:") * 1024; }

uint64_t residentBytes() { return kbFrom("/proc/self/status", "VmRSS:") * 1024; }

namespace {

struct TypeUse {
    uint64_t count = 0, bytes = 0;
};

// The owners of resident memory. full walks every datum, list and icon cell (O(world)); otherwise only counters
// that the heap already keeps are read, and byte figures that need the walk are left at zero.
void collectOwners(Interp& in, bool full, std::vector<Owner>& owners, std::unordered_map<uint32_t, TypeUse>& byType) {
    Heap& heap = in.heap;

    // Datums, by kind of table and by DM type.
    std::vector<std::pair<const char*, Tag>> kinds = {
        {"obj", Tag::Obj}, {"mob", Tag::Mob}, {"datum", Tag::Datum}, {"area", Tag::Area}, {"client", Tag::Client}};
    uint64_t datumBytes = 0, datumCount = 0;
    std::string kindLine;
    for (auto& [name, tag] : kinds) {
        IdTable& tab = heap.table(tag);
        uint64_t n = full ? 0 : tab.liveCount();
        for (uint32_t id = 0, end = full ? tab.bound() : 0; id < end; ++id) {
            auto* d = static_cast<Datum*>(tab.get(id));
            if (!d) continue;
            ++n;
            uint64_t sz = (tag == Tag::Datum ? sizeof(Datum) : sizeof(Atom)) + d->writtenVars() * (sizeof(Value) + 2);
            TypeUse& u = byType[d->vmFlags];
            u.count++;
            u.bytes += sz;
            datumBytes += sz;
        }
        datumCount += n;
        kindLine += std::string(" ") + name + "=" + std::to_string(n);
    }
    owners.push_back({"datums", datumBytes,
                      std::to_string(datumCount) + " objects:" + kindLine +
                          ", images=" + std::to_string(heap.table(Tag::Image).liveCount())});
    {
        uint64_t turfs = heap.table(Tag::Turf).liveCount();
        owners.push_back(
            {"turfs", turfs * sizeof(Atom), std::to_string(turfs) + " turfs at the size of an atom (a floor)"});
    }

    // Lists.
    {
        IdTable& tab = heap.table(Tag::List);
        uint64_t n = 0, elems = 0, bytes = 0;
        std::vector<std::pair<uint32_t, uint32_t>> big;  // capacity, id
        if (!full) n = tab.liveCount();
        for (uint32_t id = 0, end = full ? tab.bound() : 0; id < end; ++id) {
            auto* l = static_cast<List*>(tab.get(id));
            if (!l) continue;
            ++n;
            elems += l->size();
            bytes += sizeof(List) + uint64_t(l->capacity()) * sizeof(Value);
            big.push_back({l->capacity(), id});
        }
        std::sort(big.rbegin(), big.rend());
        std::string d = std::to_string(n) + " lists, " + std::to_string(elems) + " elements; largest capacities:";
        for (size_t i = 0; i < big.size() && i < 5; ++i)
            d += " " + std::to_string(big[i].first) + "(\\ref " + std::to_string(big[i].second) + ")";
        owners.push_back({"lists", bytes, d});
    }

    owners.push_back(
        {"strings", heap.strings().tableBytes(), std::to_string(heap.strings().size()) + " live strings (table only)"});
    {
        uint64_t idb = 0;
        for (Tag t : {Tag::Turf, Tag::Obj, Tag::Mob, Tag::Area, Tag::Client, Tag::Image, Tag::List, Tag::Datum})
            idb += heap.table(t).bytes();
        owners.push_back({"id tables", idb, "id-to-object pointer chunks"});
    }

    // Icon caches.
    {
        std::unordered_set<const icon::Cell*> seen;
        uint64_t files = 0, derived = 0, objs = 0;
        if (full) {
            for (auto& [k, v] : in.iconFiles) files += v ? cellBytes(*v, seen) : 0;
            for (auto& [k, v] : in.iconCache) derived += v ? cellBytes(*v, seen) : 0;
            for (auto& [k, v] : in.iconData) objs += v ? cellBytes(*v, seen) : 0;
        }
        owners.push_back({"icon caches", files + derived + objs,
                          "parsed .dmi files " + mib(files) + " (" + std::to_string(in.iconFiles.size()) +
                              "), derived icons " + mib(derived) + " (" + std::to_string(in.iconCache.size()) +
                              "), /icon objects " + mib(objs) + " (" + std::to_string(in.iconData.size()) + ")"});
    }

    // The world's resource file is mapped; its pages count toward resident memory only as they are read.
    if (in.prog.rsc) {
        uint64_t total = 0;
        for (const dmb::RscResource& r : in.prog.rsc->resources) total += r.length;
        owners.push_back({"resources", total,
                          std::to_string(in.prog.rsc->resources.size()) +
                              " files in the .rsc (upper bound: mapped pages count only once read)"});
    }

    owners.push_back({"tasks", 0,
                      std::to_string(in.pending()) + " pending, " + std::to_string(in.savefiles.size()) +
                          " savefiles, " + std::to_string(in.dbObjs.size()) + " database objects"});
}

}  // namespace

std::string memoryReport(Interp& in, uint64_t rss, uint64_t limit) {
    std::string out;
    char b[256];
    std::snprintf(b, sizeof b,
                  "within: MEMORY CAP EXCEEDED: resident %s > limit %s (world.time=%.1f, %llu instructions)\n",
                  mib(rss).c_str(), mib(limit).c_str(), in.worldTime(), (unsigned long long)in.stats.instrs);
    out += b;
    if (in.curTask && in.curTask->top)
        out += in.traceBlock(in.curTask->top, "memory cap") + "\n";
    else
        out += "no DM proc was running\n";

    std::vector<Owner> owners;
    std::unordered_map<uint32_t, TypeUse> byType;
    collectOwners(in, true, owners, byType);
    std::sort(owners.begin(), owners.end(), [](const Owner& a, const Owner& c) { return a.bytes > c.bytes; });
    uint64_t known = 0;
    out += "top memory owners (estimates; resident " + mib(rss) + "):\n";
    for (const Owner& o : owners) {
        known += o.bytes;
        std::snprintf(b, sizeof b, "  %-12s %8s  ", o.name.c_str(), mib(o.bytes).c_str());
        out += b + o.detail + "\n";
    }
    out += "  unaccounted  " + mib(rss > known ? rss - known : 0) +
           "  allocator overhead, frames, code, everything not listed\n";

    std::vector<std::pair<uint64_t, uint32_t>> types;
    for (auto& [t, u] : byType) types.push_back({u.bytes, t});
    std::sort(types.rbegin(), types.rend());
    out += "datums by DM type (count, estimated bytes):\n";
    for (size_t i = 0; i < types.size() && i < 12; ++i) {
        uint32_t t = types[i].second;
        const TypeUse& u = byType[t];
        std::snprintf(b, sizeof b, "  %9llu  %8s  ", (unsigned long long)u.count, mib(u.bytes).c_str());
        out += b + (t < static_cast<uint32_t>(in.prog.typeCount()) ? in.prog.types[t]->path : std::string("?")) + "\n";
    }
    return out;
}

std::string memoryOwnerLine(Interp& in, bool full) {
    std::vector<Owner> owners;
    std::unordered_map<uint32_t, TypeUse> byType;
    collectOwners(in, full, owners, byType);
    std::string out = "owners rss=" + mib(residentBytes()) + " malloc=" + mib(mallocInUse());
    for (const Owner& o : owners) {
        if (o.name == "tasks") continue;
        std::string key = o.name;
        for (char& c : key)
            if (c == ' ') c = '_';
        out += " " + key + "=" + (full || o.bytes ? mib(o.bytes) : std::string("-")) + "[" + o.detail + "]";
    }
    if (full) {
        std::vector<std::pair<uint64_t, uint32_t>> types;
        for (auto& [t, u] : byType) types.push_back({u.bytes, t});
        std::sort(types.rbegin(), types.rend());
        out += " types[";
        for (size_t i = 0; i < types.size() && i < 5; ++i) {
            uint32_t t = types[i].second;
            out += (i ? " " : "") + (t < static_cast<uint32_t>(in.prog.typeCount()) ? in.prog.types[t]->path : "?") +
                   "=" + std::to_string(byType[t].count) + "/" + mib(types[i].first);
        }
        out += "]";
    }
    return out;
}

void memCapStart(uint64_t limit, Interp* (*interp)()) {
    if (!limit) return;
    gLimit = limit;
    gInterp = interp;
    std::thread([] {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            uint64_t rss = residentBytes();
            if (rss <= gLimit) continue;
            gTripRss = rss;
            gMemCapTripped = true;
            std::this_thread::sleep_for(std::chrono::seconds(kGraceSeconds));
            // The game thread never reached a check: it is inside one long proc. Report from here.
            Interp* in = gInterp ? gInterp() : nullptr;
            std::fprintf(stderr,
                         "within: MEMORY CAP EXCEEDED: resident %s > limit %s; the game thread did not answer in %ds, "
                         "so this is the short report\n",
                         mib(residentBytes()).c_str(), mib(gLimit).c_str(), kGraceSeconds);
            if (in && in->curTask && in->curTask->top) {
                std::string t = in->traceBlock(in->curTask->top, "memory cap");
                std::fprintf(stderr, "%s\n", t.c_str());
            }
            std::fflush(stderr);
            _exit(kExitCode);
        }
    }).detach();
}

void memCapCheck(Interp& in) {
    if (!gMemCapTripped.load(std::memory_order_relaxed)) return;
    std::string r = memoryReport(in, std::max<uint64_t>(gTripRss, residentBytes()), gLimit);
    std::fputs(r.c_str(), stderr);
    std::fflush(stderr);
    std::fflush(stdout);
    _exit(kExitCode);
}

}  // namespace within::vm
