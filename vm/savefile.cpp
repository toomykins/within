// A value is kept in the bytes the file has for it: a tag, then
//   00 null            01 text              02 file: length, id, name, bytes     03 type or proc path
//   04 number          09 look (old form)   0b object: path to its node          0c repeat: path, offset in its bytes
//   0d list            0e look              0f matrix        10 pixloc           11 vector          12 alist
// A list is runs of plain and of associated items in turn, plain first; a run begins at the item that ended the one
// before it. An object is a node named ".N" that has a `type` and an entry for each var.
#include "savefile.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include "core/devenv.h"
#include "icon.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

namespace fs = std::filesystem;

// What one `<<` has written, with what the Write() procs it runs add to it: a thing met again is a reference.
struct SaveWriting {
    struct Spot {
        SaveRef node;
        uint32_t at = 0;
    };
    std::unordered_map<const Datum*, SaveRef> objects;
    std::unordered_map<uint64_t, Spot> shared;  // lists, files and looks
    std::vector<Value> held;                    // keeps their ids from being given out again
    std::vector<std::pair<Value, SaveRef>> later;
    int depth = 0;
};

struct SaveReading {
    std::unordered_map<uint32_t, Value> objects;  // by node
    std::unordered_map<uint64_t, Value> shared;   // by node << 32 | offset
    std::vector<std::pair<Value, SaveRef>> later;
    int depth = 0;
    size_t items = 0;
};

namespace {

constexpr int kMaxListDepth = 2000;   // lists in lists
constexpr int kMaxObjectDepth = 200;  // objects filled inside one another; the rest wait their turn
constexpr size_t kMaxNodes = size_t(1) << 24, kMaxItems = size_t(1) << 24;
constexpr size_t kMaxText = size_t(1) << 28;  // what one ExportText() gives
constexpr uintmax_t kMaxFile = uintmax_t(1) << 30;
constexpr uint32_t kRoot = 0, kNone = 0xffffffffu;

enum : uint8_t {
    kNull = 0,
    kText = 1,
    kFile = 2,
    kPath = 3,
    kNumber = 4,
    kOldLook = 9,
    kObject = 0x0b,
    kRepeat = 0x0c,
    kList = 0x0d,
    kLook = 0x0e,
    kMatrix = 0x0f,
    kPixloc = 0x10,
    kVector = 0x11,
    kAlist = 0x12,
};

// ---- the tree ----------------------------------------------------------------------------------------

uint64_t indexKey(uint32_t parent, const Value& name) { return uint64_t(parent) << 32 | name.str()->id(); }

uint32_t findChild(const SaveTree& t, uint32_t parent, const Value& name) {
    auto it = t.index.find(indexKey(parent, name));
    return it == t.index.end() ? kNone : it->second;
}

void hang(SaveTree& t, uint32_t id, uint32_t parent, const Value& name) {
    SaveNode& n = t.nodes[id];
    n.parent = parent;
    n.name = name;
    n.serial = ++t.serials;
    n.at = uint32_t(t.nodes[parent].kids.size());
    t.nodes[parent].kids.push_back(id);
    t.index[indexKey(parent, name)] = id;
}

uint32_t makeChild(SaveTree& t, uint32_t parent, const Value& name) {
    if (uint32_t have = findChild(t, parent, name); have != kNone) return have;
    if (t.nodes.size() - t.freeIds.size() >= kMaxNodes) throw std::length_error("savefile");
    uint32_t id;
    if (!t.freeIds.empty()) {
        id = t.freeIds.back();
        t.freeIds.pop_back();
    } else {
        id = uint32_t(t.nodes.size());
        t.nodes.emplace_back();
    }
    hang(t, id, parent, name);
    return id;
}

// Takes a node out with everything under it, the innermost first.
void removeNode(SaveTree& t, uint32_t id) {
    std::vector<uint32_t> all{id};
    for (size_t i = 0; i < all.size(); ++i)
        for (const uint32_t kid : t.nodes[all[i]].kids) all.push_back(kid);
    SaveNode& up = t.nodes[t.nodes[id].parent];
    const uint32_t at = t.nodes[id].at;
    up.kids[at] = up.kids.back();
    t.nodes[up.kids[at]].at = at;
    up.kids.pop_back();
    for (size_t i = all.size(); i-- > 0;) {
        SaveNode& n = t.nodes[all[i]];
        t.index.erase(indexKey(n.parent, n.name));
        n = SaveNode();
        t.freeIds.push_back(all[i]);
    }
}

bool dotName(const Value& v) { return !v.str()->view().empty() && v.str()->view()[0] == '.'; }

std::vector<uint32_t> kidsInOrder(const SaveTree& t, uint32_t id) {
    std::vector<uint32_t> k = t.nodes[id].kids;
    std::sort(k.begin(), k.end());
    return k;
}

// An entry's value goes with the objects it had.
void clearValue(SaveTree& t, uint32_t id) {
    t.nodes[id].data.clear();
    for (uint32_t k : kidsInOrder(t, id))
        if (dotName(t.nodes[k].name)) removeNode(t, k);
}

// Ask makes what is missing for the time being, as looking there does: that does not go to the file.
enum class Find { Only, Make, Ask };

uint32_t resolve(Interp& in, SaveTree& t, uint32_t from, std::string_view path, Find how) {
    uint32_t at = !path.empty() && path[0] == '/' ? kRoot : from;
    for (size_t i = 0; i <= path.size();) {
        size_t e = std::min(path.find('/', i), path.size());
        std::string_view seg = path.substr(i, e - i);
        i = e + 1;
        if (seg.empty() || seg == ".") continue;
        if (seg == "..") {
            at = at == kRoot ? kRoot : t.nodes[at].parent;
            continue;
        }
        const Value name = in.str(seg);
        uint32_t next = findChild(t, at, name);
        if (next == kNone) {
            if (how == Find::Only) return kNone;
            next = makeChild(t, at, name);
            t.nodes[next].asked = how == Find::Ask;
        }
        at = next;
    }
    return at;
}

std::vector<uint32_t> wayUp(const SaveTree& t, uint32_t id) {
    std::vector<uint32_t> out{id};
    while (out.back() != kRoot) out.push_back(t.nodes[out.back()].parent);
    return out;
}

std::string pathOf(const SaveTree& t, uint32_t id) {
    std::string out;
    const std::vector<uint32_t> up = wayUp(t, id);
    for (size_t i = up.size() - 1; i-- > 0;) {
        out += '/';
        out += t.nodes[up[i]].name.str()->view();
    }
    return out.empty() ? "/" : out;
}

// How a value of one node names another node.
std::string pathFrom(const SaveTree& t, uint32_t from, uint32_t to) {
    if (from == to) return "";
    if (from == kRoot) return "/" + pathOf(t, to);
    if (t.nodes[to].parent == from) return std::string(t.nodes[to].name.str()->view());  // most are
    std::vector<uint32_t> a = wayUp(t, from), b = wayUp(t, to);
    while (!a.empty() && !b.empty() && a.back() == b.back()) a.pop_back(), b.pop_back();
    std::string out;
    for (size_t i = 0; i < a.size(); ++i) out += i ? "/.." : "..";
    for (size_t i = b.size(); i-- > 0;) {
        if (!out.empty()) out += '/';
        out += t.nodes[b[i]].name.str()->view();
    }
    return out;
}

// ---- bytes -------------------------------------------------------------------------------------------

template <class T>
void put(std::string& out, T v) {
    out.append(reinterpret_cast<const char*>(&v), sizeof v);
}

void putText(std::string& out, std::string_view s, bool wide) {
    if (wide && s.size() >= 0xffff) {
        put(out, uint16_t(0xffff));
        put(out, uint32_t(s.size()));
    } else {
        s = s.substr(0, 0xfffe);
        put(out, uint16_t(s.size()));
    }
    out += s;
}

void putNumber(std::string& out, float v) {
    out += char(kNumber);
    put(out, v);
}

struct Cursor {
    std::string_view d;
    size_t at = 0;
    bool bad = false;

    template <class T>
    T get() {
        T v{};
        if (bad || d.size() - at < sizeof v) {
            bad = true;
            return v;
        }
        std::memcpy(&v, d.data() + at, sizeof v);
        at += sizeof v;
        return v;
    }
    std::string_view take(size_t n) {
        if (bad || d.size() - at < n) {
            bad = true;
            return {};
        }
        at += n;
        return d.substr(at - n, n);
    }
    std::string_view text(bool wide) {
        const uint16_t n = get<uint16_t>();
        return take(wide && n == 0xffff ? get<uint32_t>() : n);
    }
};

uint32_t resCrc(std::string_view d) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i << 24;
            for (int k = 0; k < 8; ++k) c = (c & 0x80000000u) ? (c << 1) ^ 0xAFu : c << 1;
            t[i] = c;
        }
        return t;
    }();
    uint32_t crc = 0xFFFFFFFFu;
    for (char b : d) crc = crc << 8 ^ table[(crc >> 24 ^ uint8_t(b)) & 255];
    return crc;
}

uint8_t fileKind(std::string_view name) {
    static constexpr std::pair<std::string_view, uint8_t> kinds[] = {
        {"mid", 1}, {"midi", 1}, {"mod", 1},  {"it", 1},   {"s3m", 1},   {"xm", 1},   {"wav", 2},
        {"ogg", 2}, {"mp3", 2},  {"aiff", 2}, {"raw", 2},  {"wma", 2},   {"dmi", 3},  {"bmp", 5},
        {"png", 6}, {"zip", 9},  {"rsc", 10}, {"jpg", 11}, {"jpeg", 11}, {"gif", 13}, {"ttf", 14}};
    if (name.empty()) return 3;
    const size_t dot = name.rfind('.');
    std::string ext(dot == std::string_view::npos ? std::string_view() : name.substr(dot + 1));
    for (char& c : ext)
        if (c >= 'A' && c <= 'Z') c = char(c + 32);
    for (const auto& [e, k] : kinds)
        if (e == ext) return k;
    return 0;
}

constexpr uint8_t kSaveKind = 7;

void putFile(std::string& out, std::string_view name, std::string_view bytes, uint8_t kind) {
    out += char(kFile);
    put(out, uint32_t(bytes.size()));
    put(out, resCrc(bytes));
    out += char(kind);
    putText(out, name, false);
    out += bytes;
}

// ---- the .sav file -----------------------------------------------------------------------------------

constexpr uint32_t kNewest = 516;
constexpr uint16_t kVectorBuild = 1641, kAlistBuild = 1660;

void needs(SaveTree& t, uint32_t version, uint16_t build = 0) {
    if (std::pair(version, build) <= std::pair(t.need, t.needBuild)) return;
    t.need = version, t.needBuild = build;
}

std::string masked(std::string_view s, uint8_t key) {
    std::string out(s);
    for (char& c : out) {
        c = char(uint8_t(c) ^ key);
        key = uint8_t(key + 9);
    }
    return out;
}

std::string fileBytes(const SaveTree& t) {
    std::string out;
    auto record = [&](const std::string& r) {
        put(out, uint32_t(r.size()));
        out += '\1';
        out += r;
    };
    std::string r;
    put(r, kNewest);
    put(r, t.need);
    put(r, uint16_t(t.need > 295 ? t.need : 0));
    put(r, t.needBuild);
    put(r, t.version);
    put(r, t.build);
    record(r);
    std::vector<char> keep(t.nodes.size(), 0);
    for (uint32_t id = 0; id < t.nodes.size(); ++id) {
        const SaveNode& n = t.nodes[id];
        if (!n.serial || (n.asked && n.data.empty())) continue;
        for (uint32_t k = id; !keep[k]; k = t.nodes[k].parent) keep[k] = 1;
    }
    for (uint32_t id = 0; id < t.nodes.size(); ++id) {
        const SaveNode& n = t.nodes[id];
        if (!keep[id]) continue;
        const std::string_view name = id == kRoot ? std::string_view() : n.name.str()->view().substr(0, 255);
        r.clear();
        put(r, id);
        put(r, id == kRoot ? kNone : n.parent);
        r += char(name.size());
        r += masked(name, 0x53);
        put(r, uint32_t(n.data.size()));
        r += masked(n.data, 0x3a);
        record(r);
    }
    return out;
}

// False when these bytes are no savefile. Entries that lead nowhere are left out.
bool loadBytes(Interp& in, SaveTree& t, std::string_view bytes) {
    if (bytes.empty()) return true;
    Cursor c{bytes};
    struct Rec {
        uint32_t id, parent;
        std::string name, data;
    };
    std::vector<Rec> recs;
    bool first = true;
    while (c.at < bytes.size()) {
        const uint32_t len = c.get<uint32_t>();
        const uint8_t used = c.get<uint8_t>();
        const std::string_view r = c.take(len);
        if (c.bad || used > 1) return false;
        if (first) {
            Cursor h{r};
            h.take(4);
            t.need = std::max(h.get<uint32_t>(), t.need);
            h.take(2);
            t.needBuild = h.get<uint16_t>();
            t.version = h.get<uint16_t>();
            t.build = h.get<uint16_t>();
            if (h.bad) return false;
            first = false;
            continue;
        }
        if (!used) continue;
        Cursor n{r};
        Rec e;
        e.id = n.get<uint32_t>();
        e.parent = n.get<uint32_t>();
        e.name = masked(n.take(n.get<uint8_t>()), 0x53);
        e.data = masked(n.take(n.get<uint32_t>()), 0x3a);
        if (n.bad) return false;
        recs.push_back(std::move(e));
    }
    std::stable_sort(recs.begin(), recs.end(), [](const Rec& a, const Rec& b) { return a.id < b.id; });
    // Ids that are far apart are drawn together, in the same order.
    std::unordered_map<uint32_t, uint32_t> ids;
    const bool sparse = !recs.empty() && recs.back().id > recs.size() * 4 + 1024;
    for (const Rec& e : recs) {
        if (!sparse || e.id == kRoot)
            ids.emplace(e.id, e.id);
        else
            ids.emplace(e.id, uint32_t(ids.size() + (ids.count(kRoot) ? 0 : 1)));
    }
    std::unordered_map<uint32_t, std::vector<size_t>> under;
    std::vector<char> seen(recs.size(), 0);
    for (size_t i = 0; i < recs.size(); ++i) {
        if (i && recs[i].id == recs[i - 1].id) continue;
        if (recs[i].id == kRoot)
            t.nodes[kRoot].data = std::move(recs[i].data);
        else if (!recs[i].name.empty() && recs[i].name.find('/') == std::string::npos)
            under[recs[i].parent].push_back(i);
    }
    uint32_t top = 0;
    for (const auto& [was, now] : ids) top = std::max(top, now);
    t.nodes.resize(size_t(top) + 1);
    std::vector<uint32_t> todo{kRoot};
    while (!todo.empty()) {
        const uint32_t was = todo.back();
        todo.pop_back();
        auto it = under.find(was);
        if (it == under.end()) continue;
        for (size_t i : it->second) {
            if (seen[i]) continue;
            seen[i] = 1;
            const uint32_t id = ids[recs[i].id], parent = ids[was];
            const Value name = in.str(recs[i].name);
            if (findChild(t, parent, name) != kNone) continue;
            hang(t, id, parent, name);
            t.nodes[id].data = std::move(recs[i].data);
            todo.push_back(recs[i].id);
        }
    }
    for (uint32_t id = top; id > 0; --id)
        if (!t.nodes[id].serial) t.freeIds.push_back(id);
    return true;
}

bool diskEnabled() {
    static const bool off = [] {
        const char* e = devEnv("WITHIN_SAVEFILE_DISK");
        return e && std::string_view(e) == "0";
    }();
    return !off;
}

void changed(Interp& in, const std::shared_ptr<SaveTree>& t) {
    if (t->dirty || t->disk.empty()) return;
    t->dirty = true;
    in.saveDirty.push_back(t);
}

void writeDisk(SaveTree& t) {
    t.dirty = false;
    if (t.disk.empty() || t.readOnly) return;
    const std::string body = fileBytes(t), tmp = t.disk + ".tmp";
    std::error_code ec;
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        o.write(body.data(), std::streamsize(body.size()));
        o.close();
        if (!o) {
            fs::remove(tmp, ec);
            return;
        }
    }
    fs::rename(tmp, t.disk, ec);
}

// ---- what an old file can hold ------------------------------------------------------------------------

struct Features {
    bool look, exact;  // matrices and looks; vectors, pixlocs and alists
};

// The file's version, the world's own where the file names none.
Features featuresOf(const Interp& in, const SaveTree& t) {
    int v = t.version, b = t.build;
    if (!v) v = in.prog.dmb.header.minVersion, b = b ? b : 0xffff;
    return {v >= 515, v > 516 || (v == 516 && b >= 1660)};
}

// ---- values into bytes --------------------------------------------------------------------------------

SaveStore* storeOf(Interp& in, const Value& v) {
    if (!v.isHeap() || v.isString() || v.isList() || in.typeOf(v) != in.prog.saveType) return nullptr;
    auto it = in.savefiles.find(v.datum());
    return it == in.savefiles.end() ? nullptr : &it->second;
}

ProcInfo* hookOf(Interp& in, const Value& obj, const char* name) {
    const DmString* n = in.heap.strings().find(name);
    return n ? in.prog.findProc(in.typeOf(obj), n) : nullptr;
}

// A Write() or Read() of the world's, with the savefile at the object's node while it runs.
void runIn(Interp& in, Frame& f, const Value& sf, SaveStore& at, SaveRef node, ProcInfo* p, const Value& obj) {
    const SaveRef cwd = at.cwd;
    const size_t pos = at.pos;
    const bool toRead = at.toRead;
    at.cwd = node;
    at.pos = 0;
    at.toRead = false;
    in.prog.code(*p);
    in.callFromNative(p, obj, {sf}, f.usr);
    if (SaveStore* s = storeOf(in, sf)) s->cwd = cwd, s->pos = pos, s->toRead = toRead;
}

bool plainMatrix(const Aff& a) { return a == Aff{1, 0, 0, 0, 1, 0}; }

bool isPathTag(Tag t) {
    return t == Tag::DatumType || t == Tag::MobType || t == Tag::ObjType || t == Tag::TurfType || t == Tag::AreaType ||
           t == Tag(0x26);
}

struct Writer {
    Interp& in;
    Frame& f;
    Value sf;
    SaveWriting& w;
    std::shared_ptr<SaveTree> tree;
    Status st = Status::Ok;

    SaveTree& t() { return *tree; }

    // A thing already written is named by where it is; otherwise it is noted as being here.
    bool repeat(uint64_t key, const Value& v, uint32_t node, std::string& out) {
        auto [it, fresh] = w.shared.try_emplace(key, SaveWriting::Spot{t().ref(node), uint32_t(out.size())});
        if (fresh) {
            w.held.push_back(v);
            return false;
        }
        if (!t().alive(it->second.node)) {
            it->second = {t().ref(node), uint32_t(out.size())};
            return false;
        }
        const std::string path = pathFrom(t(), node, it->second.node.id);
        out += char(kRepeat);
        putText(out, path, false);
        put(out, it->second.at);
        return true;
    }

    void bad(int tag) {
        in.logLine("BUG: Attempted to write ref type " + std::to_string(tag));
        st = in.raise(f, "bad output");
    }

    void number(std::string& out, float v) { putNumber(out, v); }

    void list(const List* l, uint32_t node, std::string& out, std::vector<Value>& objs, int depth) {
        const uint32_t n = l->size();
        out += char(kList);
        std::vector<char> assoc(n, 0);
        if (l->hasAssoc())
            for (uint32_t i = 0; i < n; ++i) assoc[i] = l->assocHas(l->at(i));
        uint32_t i = 0;
        bool inAssoc = false, first = true;
        for (;;) {
            uint32_t e = i;
            if (!first) ++e;
            while (e < n && bool(assoc[e]) == inAssoc) ++e;
            const bool more = e < n;
            const uint32_t count = e - i + (more ? 1 : 0);
            put(out, count);
            out += char(more);
            for (uint32_t k = i; k < i + count && st == Status::Ok; ++k) {
                if (first || k > i) value(l->at(k), node, out, objs, depth + 1);
                if (inAssoc && !(more && k == i + count - 1)) value(l->assocGet(l->at(k)), node, out, objs, depth + 1);
            }
            if (!more || st != Status::Ok) return;
            i = e;
            inAssoc = !inAssoc;
            first = false;
        }
    }

    // The vars of a look, in the order a file has them.
    static const std::vector<const char*>& lookNames() {
        static const std::vector<const char*> k = {"name",
                                                   "desc",
                                                   "suffix",
                                                   "text",
                                                   "icon",
                                                   "icon_state",
                                                   "overlays",
                                                   "underlays",
                                                   "dir",
                                                   "layer",
                                                   "pixel_x",
                                                   "pixel_y",
                                                   "pixel_z",
                                                   "pixel_w",
                                                   "luminosity",
                                                   "opacity",
                                                   "density",
                                                   "gender",
                                                   "invisibility",
                                                   "infra_luminosity",
                                                   "mouse_opacity",
                                                   "mouse_over_pointer",
                                                   "mouse_drag_pointer",
                                                   "mouse_drop_zone",
                                                   "override",
                                                   "appearance_flags",
                                                   "maptext",
                                                   "transform",
                                                   "color",
                                                   "alpha",
                                                   "blend_mode",
                                                   "maptext_width",
                                                   "maptext_height",
                                                   "maptext_x",
                                                   "maptext_y",
                                                   "plane",
                                                   "filters",
                                                   "screen_loc",
                                                   "glide_size",
                                                   "animate_movement",
                                                   "vis_flags",
                                                   "render_source",
                                                   "render_target",
                                                   "icon_w",
                                                   "icon_z"};
        return k;
    }

    // A var of a look as text overlays, icons and paths have it before anything is set.
    Value lookVar(const Value& look, const char* name) {
        const DmString* n = in.heap.strings().find(name);
        const uint16_t s = n ? look.datum()->type()->slotOf(n) : ObjType::kNoSlot;
        return s == ObjType::kNoSlot ? Value() : look.datum()->peek(s);
    }

    void look(const Value& v, uint32_t node, std::string& out, std::vector<Value>& objs, int depth) {
        const Value l = in.lookOf(v);
        const uint32_t aux = l.datum()->vmAux;
        const int image = in.prog.typeByPath("/image"), mutableType = in.prog.typeByPath("/mutable_appearance");
        int base = aux == Interp::kTextAppearance ? -1 : aux ? int(aux) - 1 : image;
        if (base == mutableType) base = -1;
        const Features has = featuresOf(in, t());
        if (!has.look) {
            uint8_t flags = 0;
            std::string body;
            const Value icon = lookVar(l, "icon"), state = lookVar(l, "icon_state"), text = lookVar(l, "text");
            auto num = [&](uint8_t bit, const char* n, float plain) {
                const float x = numOf(lookVar(l, n));
                if (x != plain) flags |= bit, putNumber(body, x);
            };
            std::string head;  // the icon's offset counts from the start of the bytes
            if (!icon.isNull()) {
                flags |= 1;
                std::string all = out + std::string(2, '\0');
                const size_t was = all.size();
                value(icon, node, all, objs, depth + 1);
                body = all.substr(was);
            }
            if (state.isString() && !state.str()->view().empty()) {
                flags |= 2;
                body += char(kText);
                putText(body, state.str()->view(), true);
            }
            num(4, "layer", -1);
            num(0x10, "pixel_x", 0);
            num(0x20, "pixel_y", 0);
            if (text.isString() && !text.str()->view().empty()) {
                flags |= 0x40;
                body += char(kText);
                putText(body, text.str()->view(), true);
            }
            num(0x80, "pixel_z", 0);
            out += char(kOldLook);
            out += char(flags);
            out += body;
            return;
        }
        if (!worn) needs(t(), 515);
        out += char(kLook);
        Value plain;
        if (base >= 0) {
            out += char(kPath);
            putText(out, in.prog.types[size_t(base)]->path, false);
            plain = base == image ? Value() : in.lookOf(in.typeValue(base));
        } else {
            out += char(kNull);
        }
        if (plain.isNull()) {
            Value blank = in.instantiate(image);
            imageDefaults(in, blank);
            if (base < 0) setVisual(in, blank, "plane", Value::number(0));
            plain = in.lookOf(blank);
        }
        const size_t countAt = out.size();
        uint32_t count = 0;
        put(out, count);
        for (const char* n : lookNames()) {
            Value now = lookVar(l, n), was = lookVar(plain, n);
            const std::string_view name = n;
            if (now.identical(was) || (now.isNumber() && was.isNumber() && now.num() == was.num())) continue;
            const bool emptyNow = now.isNull() || (now.isList() && !now.list()->size());
            if (emptyNow && (was.isNull() || (was.isList() && !was.list()->size()))) continue;
            // An overlay faces as its wearer does, unless image() was told a dir.
            if (name == "dir" && worn && !(l.datum()->dirState() & Datum::kDirFixed)) now = Value::number(0);
            if (name == "transform" && isMatrix(in, now) && plainMatrix(affOf(in, now)) && was.isNull()) continue;
            putText(out, name, false);
            const bool outer = std::exchange(worn, wornVar(name));
            value(now, node, out, objs, depth + 1);
            worn = outer;
            ++count;
            if (st != Status::Ok) return;
        }
        std::memcpy(&out[countAt], &count, 4);
    }

    void value(const Value& v, uint32_t node, std::string& out, std::vector<Value>& objs, int depth) {
        if (st != Status::Ok) return;
        if (v.isNull() || depth > kMaxListDepth) {
            out += char(kNull);
            return;
        }
        if (v.isNumber()) return number(out, v.num());
        if (v.isString()) {
            out += char(kText);
            putText(out, v.str()->view(), true);
            return;
        }
        if (v.isList()) {
            if (repeat(v.bits(), v, node, out)) return;
            const List* l = v.list();
            if (l->role() == List::kAlist && featuresOf(in, t()).exact) {
                out += char(kAlist);
                needs(t(), kNewest, kAlistBuild);
                put(out, l->size());
                for (const Value& k : *l) {
                    value(k, node, out, objs, depth + 1);
                    value(l->assocGet(k), node, out, objs, depth + 1);
                }
                return;
            }
            return list(l, node, out, objs, depth);
        }
        if (isPathTag(v.tag())) {
            const std::string path = in.toText(v);
            if (path == "/list" || path == "/alist" || path == "/vector" || path == "/pixloc" || path == "/world")
                return bad(path == "/list" ? 40 : 89);
            out += char(kPath);
            putText(out, path, false);
            return;
        }
        if (v.tag() == Tag::World || v.tag() == Tag::Client) return bad(int(v.tag()));
        if (in.prog.isResource(v) || in.isFileValue(v)) {
            std::vector<uint8_t> bytes;
            if (!fileBytesOf(in, v, bytes)) {
                out += char(kNull);
                return;
            }
            if (repeat(v.bits(), v, node, out)) return;
            const std::string_view data(reinterpret_cast<const char*>(bytes.data()), bytes.size());
            const dmb::RscResource* r = in.prog.resourceOf(v);
            const std::string* given = in.givenName(v);
            if (!r && !given &&
                !in.isFileValue(v))  // an icon that came out the same as a file of the world is that file
                if (r = in.prog.resourceOf(in.prog.resourceValue(resCrc(data))); r && r->length != data.size())
                    r = nullptr;
            const std::string name = r ? r->name : given ? *given : in.isFileValue(v) ? in.filePath(v) : "";
            return putFile(out, name, data, fileKind(name));
        }
        if (!v.isHeap()) return bad(int(v.tag()));
        Datum* d = v.datum();
        if (d->deleted()) {
            out += char(kNull);
            return;
        }
        if (const SaveStore* s = storeOf(in, v))
            return putFile(out, s->path, s->tree ? fileBytes(*s->tree) : "", kSaveKind);
        if (in.isFilter(v)) {
            if (d->peek(0).isList()) return list(filterShownList(v), node, out, objs, depth);
            out += char(kNull);
            return;
        }
        const Features has = featuresOf(in, t());
        if (isMatrix(in, v)) {
            const Aff a = affOf(in, v);
            if (has.look) {
                needs(t(), 515);
                out += char(kMatrix);
                for (float x : a) put(out, x);
            } else {
                out += char(kList);
                put(out, uint32_t(6));
                out += '\0';
                for (float x : a) putNumber(out, x);
            }
            return;
        }
        if (isVector(in, v)) {
            float c[3];
            const int n = vectorParts(in, v, c);
            out += char(has.exact ? kVector : kNull);
            if (!has.exact) return;
            needs(t(), kNewest, kVectorBuild);
            out += char(n);
            for (int k = 0; k < n; ++k) put(out, c[k]);
            return;
        }
        if (isPixloc(in, v)) {
            float c[3];
            pixlocXYZ(in, v, c);
            out += char(has.exact ? kPixloc : kNull);
            if (!has.exact) return;
            put(out, c[0] - 1);
            put(out, c[1] - 1);
            put(out, uint16_t(c[2] - 1));
            needs(t(), kNewest, kVectorBuild);
            return;
        }
        const bool mutableLook = in.typeOf(v) >= 0 && in.prog.types[size_t(in.typeOf(v))]->visFamily == kVisMutable;
        if (v.tag() == Tag::Image && (d->frozen() || (mutableLook && has.look))) {
            const Value l = in.lookOf(v);
            if (repeat(l.bits(), l, node, out)) return;
            return look(l, node, out, objs, depth);
        }
        auto [it, fresh] = w.objects.try_emplace(d);
        if (fresh || !t().alive(it->second)) {
            uint32_t n = uint32_t(t().nodes[node].kids.size());
            Value name = in.str("." + std::to_string(n));
            while (findChild(t(), node, name) != kNone) name = in.str("." + std::to_string(++n));
            it->second = t().ref(makeChild(t(), node, name));
            w.held.push_back(v);
            objs.push_back(v);
        }
        const std::string path = pathFrom(t(), node, it->second.id);
        out += char(kObject);
        putText(out, path, false);
    }

    const List* filterShownList(const Value& v) {
        const Value shown = in.filterShown(v);
        if (!shown.isList()) return v.datum()->peek(0).list();
        w.held.push_back(shown);
        return shown.list();
    }

    static bool wornVar(std::string_view name) { return name == "overlays" || name == "underlays"; }
    bool worn = false;  // the looks being written are the overlays of something

    // `node << v`, and the objects that brings along, the last one named first.
    void entry(uint32_t node, const Value& v, bool append) {
        if (!append) clearValue(t(), node);
        std::string out = std::move(t().nodes[node].data);
        t().nodes[node].data.clear();
        std::vector<Value> objs;
        const Value& name = t().nodes[node].name;
        const bool was = std::exchange(worn, w.depth && name.isString() && wornVar(name.str()->view()));
        value(v, node, out, objs, 0);
        worn = was;
        t().nodes[node].data = std::move(out);
        for (size_t i = objs.size(); i-- > 0 && st == Status::Ok;) {
            const SaveRef r = w.objects[objs[i].datum()];
            if (w.depth >= kMaxObjectDepth && !hookOf(in, objs[i], "Write"))
                w.later.emplace_back(objs[i], r);
            else
                object(objs[i], r);
        }
        if (w.depth) return;
        while (!w.later.empty() && st == Status::Ok) {
            auto [obj, r] = w.later.back();
            w.later.pop_back();
            object(obj, r);
        }
    }

    void child(uint32_t node, const char* name, const Value& v) { entry(makeChild(t(), node, in.str(name)), v, false); }

    void object(const Value& obj, SaveRef r) {
        if (!t().alive(r) || obj.datum()->deleted()) return;
        const int type = in.typeOf(obj);
        ++w.depth;
        child(r.id, "type", in.typeValue(type));
        if (obj.tag() == Tag::Turf) {
            int x, y, z;
            in.coordsOf(in.atomOf(obj), x, y, z);
            child(r.id, "x", Value::number(float(x)));
            child(r.id, "y", Value::number(float(y)));
            child(r.id, "z", Value::number(float(z)));
        }
        if (ProcInfo* p = hookOf(in, obj, "Write")) {
            SaveStore* s = storeOf(in, sf);
            if (!s) {
                st = Status::Ok;
            } else {
                runIn(in, f, sf, *s, r, p, obj);
            }
        } else {
            vars(obj, r);
        }
        --w.depth;
    }

    // Whether the type gives this var a value when a thing is made, so that a null in it means something.
    bool madeWith(const TypeInfo& ti, const DmString* name) {
        const uint16_t slot = ti.ot->slotOf(name);
        for (const InitStep& s : ti.plan) {
            if (s.kind == InitStep::List && s.slot == slot) return true;
            if (s.kind != InitStep::Thunk || !s.thunk) continue;
            for (const VRNode& n : in.prog.code(*s.thunk).vr)
                if (n.name == name) return true;
        }
        return false;
    }

    bool worthWriting(const Value& obj, const DmString* name, Value& now) {
        const TypeInfo& ti = *in.prog.types[size_t(in.typeOf(obj))];
        if (ti.visFamily == kVisMutable) {  // an old file has these of every mutable_appearance
            const std::string_view n = name->view();
            const bool list = n == "overlays" || n == "underlays" || n == "filters";
            if (list && now.isNull()) now = makeList(in);
            if (list || n == "plane") return true;
        }
        Value was;
        in.initialOf(f, obj, name, was);
        if (now.isNull()) return !was.isNull() || madeWith(ti, name);
        if (now.identical(was) || (now.isNumber() && was.isNumber() && now.num() == was.num())) return false;
        const bool atom = ti.atomKind || ti.dirRule == 2;
        if (!atom) return true;
        const std::string_view n = name->view();
        if (now.isList() && !now.list()->size() &&
            (n == "overlays" || n == "underlays" || n == "contents" || n == "vis_contents" || n == "filters"))
            return false;
        if (isMatrix(in, now)) return !isMatrix(in, was) || affOf(in, now) != affOf(in, was);
        return true;
    }

    // What the Write() every datum has does: the vars that are not what the type starts with.
    void vars(const Value& obj, SaveRef r) {
        const std::vector<Value> names = in.varNames(obj.datum());
        for (const Value& nv : names) {
            if (st != Status::Ok || !t().alive(r) || obj.datum()->deleted()) return;
            const DmString* name = nv.str();
            if (!in.isSavedVar(obj, name)) continue;
            Value now;
            if (iconIsIcon(in, obj) && name->view() == "icon") {
                now = iconAsResource(in, obj);
            } else if (st = in.getField(f, obj, name, now); st != Status::Ok) {
                return;
            }
            if (isRegexValue(in, obj) && name->view() == "_binobj") {
                const std::string what = in.toText(obj);
                st = in.raise(
                    f, "Failed to write variable %s._binobj to savefile %s The value being written was  (/regex).",
                    what.c_str(), storeOf(in, sf) ? storeOf(in, sf)->path.c_str() : "");
                return;
            }
            if (worthWriting(obj, name, now)) entry(makeChild(t(), r.id, nv), now, false);
        }
    }
};

// ---- bytes into values --------------------------------------------------------------------------------

// A file of its own in the server's folder of them, which DM sees under `name`. null: it could not be written.
Value keptFile(Interp& in, std::string_view name, uint64_t key, std::string_view bytes) {
    if (in.savedDir.empty()) {
        std::error_code ec;
        std::string dir = (fs::temp_directory_path(ec) / "within-save-XXXXXX").string();
        if (ec || !mkdtemp(dir.data())) return Value();
        in.savedDir = dir;
    }
    const std::string path = in.savedDir + "/" + std::to_string(key);
    std::ofstream o(path, std::ios::binary | std::ios::trunc);
    o.write(bytes.data(), std::streamsize(bytes.size()));
    o.close();
    if (!o) return Value();
    return in.savedFiles[key] = in.givenFile(path, std::string(name));
}

// A file kept in a savefile: the world's own when it has it, an icon, or a file of its own to read.
Value fileFrom(Interp& in, std::string_view name, uint32_t crc, std::string_view bytes) {
    if (Value own = in.prog.resourceValue(crc); !own.isNull())
        if (const dmb::RscResource* r = in.prog.resourceOf(own); r && r->length == bytes.size()) return own;
    const uint64_t key = uint64_t(crc) << 32 | (uint32_t(bytes.size()) ^ uint32_t(std::hash<std::string_view>()(name)));
    if (auto it = in.savedFiles.find(key); it != in.savedFiles.end()) return it->second;
    Value out;
    auto data = std::make_shared<icon::Data>();
    if (!bytes.empty() && icon::parse({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}, *data)) {
        data->file = std::make_shared<const std::vector<uint8_t>>(bytes.begin(), bytes.end());
        const uint32_t id = in.prog.newIconCache();
        in.iconCache[id] = std::move(data);
        in.copiedIcons.insert(id);
        out = Value::immediate(Tag(Program::kResourceTag), id);
    } else {
        return keptFile(in, name, key, bytes);
    }
    in.savedFiles.emplace(key, out);
    return out;
}

struct Reader {
    Interp& in;
    Frame& f;
    Value sf;
    SaveReading& r;
    std::shared_ptr<SaveTree> tree;
    Status st = Status::Ok;

    SaveTree& t() { return *tree; }

    Value path(std::string_view p) {
        if (p.find("/proc/") != std::string_view::npos || p.find("/verb/") != std::string_view::npos)
            if (const int id = in.prog.procByPath(p); id >= 0) return Value::immediate(Tag(0x26), uint32_t(id));
        const int type = in.prog.typeByPath(p);
        if (type >= 0) return in.typeValue(type);
        in.logLine("Warning: type read from file (" + std::string(p) + ") is not defined");
        return Value();
    }

    void lost(uint32_t node) { in.logLine("BUG: Missing data in savefile: " + pathOf(t(), node)); }

    // The bytes at one place of a node, as a value of their own.
    Value at(uint32_t node, size_t offset, int depth) {
        const std::string data = t().nodes[node].data;  // the procs this runs may write the entry
        Cursor c{data, offset};
        if (offset >= data.size()) {
            lost(node);
            return Value();
        }
        return value(c, node, depth);
    }

    Value repeated(Cursor& c, uint32_t node, int depth) {
        uint32_t to = node, offset = 0;
        std::string p(c.text(false));
        offset = c.get<uint32_t>();
        for (int hops = 0; !c.bad; ++hops) {
            const uint32_t next = resolve(in, t(), to, p, Find::Only);
            if (next == kNone) {
                in.logLine("BUG: Missing savefile directory " + p + " (cd=" + pathOf(t(), to) + ")");
                return Value();
            }
            to = next;
            if (auto it = r.shared.find(uint64_t(to) << 32 | offset); it != r.shared.end()) return it->second;
            const std::string& data = t().nodes[to].data;
            if (offset >= data.size()) {
                lost(to);
                return Value();
            }
            if (uint8_t(data[offset]) != kRepeat) return at(to, offset, depth + 1);
            if (hops > 64) break;
            Cursor n{data, offset + 1};
            p = n.text(false);
            offset = n.get<uint32_t>();
            if (n.bad) break;
        }
        in.logLine("BUG: Circular serial object pointer in: " + (storeOf(in, sf) ? storeOf(in, sf)->path : ""));
        return Value();
    }

    Value look(Cursor& c, uint32_t node, int depth, bool old) {
        const int image = in.prog.typeByPath("/image"), mutableType = in.prog.typeByPath("/mutable_appearance");
        int base = -1;
        std::vector<std::pair<std::string, Value>> vars;
        if (old) {
            const uint8_t flags = c.get<uint8_t>();
            static const char* const kNames[8] = {"icon",    "icon_state", "layer", "dir",
                                                  "pixel_x", "pixel_y",    "text",  "pixel_z"};
            for (int k = 0; k < 8 && !c.bad && st == Status::Ok; ++k)
                if (flags & 1 << k) vars.emplace_back(kNames[k], value(c, node, depth + 1));
            base = image;
        } else {
            const uint8_t tag = c.get<uint8_t>();
            if (tag == kPath) {
                const Value v = path(c.text(false));
                base = v.tag() == Tag::DatumType || in.typeOf(v) >= 0 ? pathType(v) : -1;
                if (base >= 0 && !in.prog.types[size_t(base)]->atomRooted && base != image) base = -1;
            } else if (tag != kNull) {
                c.bad = true;
            }
            const uint32_t n = c.get<uint32_t>();
            for (uint32_t k = 0; k < n && !c.bad && st == Status::Ok; ++k) {
                std::string name(c.text(false));
                vars.emplace_back(std::move(name), value(c, node, depth + 1));
            }
            if (tag == kNull && vars.empty()) return Value();
        }
        if (c.bad || st != Status::Ok || image < 0) return Value();
        // Without a source it is a text's or a file's look when it lies on the plane those have.
        bool loose = false, icon = false;
        for (const auto& [name, v] : vars) {
            loose |= name == "plane" && v.isNumber() && v.num() == -32767;
            icon |= name == "icon" && !v.isNull();
        }
        Value obj = in.instantiate(image);
        imageDefaults(in, obj);
        if (base >= 0 && base != image)
            copyAppearanceSource(in, obj, in.typeValue(base));
        else if (base < 0 && !loose && mutableType >= 0)
            copyAppearanceSource(in, obj, in.typeValue(mutableType));
        else if (base < 0 && !icon)
            obj.datum()->vmAux = Interp::kTextAppearance;
        for (auto& [name, v] : vars) {
            const DmString* n = in.heap.strings().find(name);
            if (!n || obj.datum()->type()->slotOf(n) == ObjType::kNoSlot || name == "loc" || name == "type") continue;
            if (name == "dir") {
                if (v.isNumber() && v.num() == 0) continue;
                obj.datum()->noteDir(depth ? Datum::kDirFixed : Datum::kDirSet);
            }
            store(obj, n, v);
            if (st != Status::Ok) return Value();
        }
        return in.lookOf(obj);
    }

    int pathType(const Value& v) {
        if (v.isNull() || v.isNumber() || v.isString() || v.isList() || v.tag() == Tag(0x26) || !isPathTag(v.tag()))
            return -1;
        return in.prog.typeByPath(in.toText(v));
    }

    Value value(Cursor& c, uint32_t node, int depth) {
        const uint64_t spot = uint64_t(node) << 32 | c.at;
        const uint8_t tag = c.get<uint8_t>();
        if (c.bad || st != Status::Ok) return Value();
        if (depth > kMaxListDepth + 8 || ++r.items > kMaxItems) {
            c.bad = true;
            return Value();
        }
        switch (tag) {
            case kNull: return Value();
            case kText: {
                const std::string_view s = c.text(true);
                return c.bad ? Value() : in.str(s);
            }
            case kFile: {
                const uint32_t n = c.get<uint32_t>(), crc = c.get<uint32_t>();
                c.take(1);
                const std::string_view name = c.text(false), bytes = c.take(n);
                if (c.bad) break;
                Value v = fileFrom(in, name, resCrc(bytes) == crc ? crc : resCrc(bytes), bytes);
                r.shared.emplace(spot, v);
                return v;
            }
            case kPath: {
                const std::string_view s = c.text(false);
                if (c.bad) break;
                return path(s);
            }
            case kNumber: {
                const float v = c.get<float>();
                return c.bad ? Value() : Value::number(v);
            }
            case kOldLook:
            case kLook: {
                Value v = look(c, node, depth, tag == kOldLook);
                r.shared.emplace(spot, v);
                return v;
            }
            case kObject: {
                const std::string p(c.text(false));
                if (c.bad) break;
                const uint32_t to = resolve(in, t(), node, p, Find::Only);
                if (to != kNone) return object(to);
                in.logLine("BUG: Missing savefile directory " + p + " (cd=" + pathOf(t(), node) + ")");
                return Value();
            }
            case kRepeat: return repeated(c, node, depth);
            case kList: {
                Value v = makeList(in);
                r.shared.emplace(spot, v);
                Value last;
                bool assoc = false, first = true, more = true;
                while (more && !c.bad && st == Status::Ok) {
                    const uint32_t n = c.get<uint32_t>();
                    more = c.get<uint8_t>() != 0;
                    if (!n && more) c.bad = true;
                    for (uint32_t k = 0; k < n && !c.bad && st == Status::Ok; ++k) {
                        if (first || k) {
                            last = value(c, node, depth + 1);
                            if (c.bad) break;
                            v.list()->append(last);
                        }
                        if (assoc && !(more && k == n - 1)) {
                            Value a = value(c, node, depth + 1);
                            if (!c.bad) v.list()->assocSet(last, std::move(a));
                        }
                    }
                    assoc = !assoc;
                    first = false;
                }
                if (!c.bad) return v;
                break;
            }
            case kAlist: {
                Value v = makeList(in);
                v.list()->setRole(List::kAlist);
                r.shared.emplace(spot, v);
                const uint32_t n = c.get<uint32_t>();
                for (uint32_t k = 0; k < n && !c.bad && st == Status::Ok; ++k) {
                    const Value key = value(c, node, depth + 1);
                    Value a = value(c, node, depth + 1);
                    if (!c.bad) alistSet(v.list(), key, std::move(a));
                }
                if (!c.bad) return v;
                break;
            }
            case kMatrix: {
                Value l = makeList(in);
                for (int k = 0; k < 6; ++k) l.list()->append(Value::number(c.get<float>()));
                return c.bad ? Value() : transformStored(in, l);
            }
            case kPixloc: {
                const float x = c.get<float>(), y = c.get<float>();
                const uint16_t z = c.get<uint16_t>();
                return c.bad ? Value() : makePixloc(in, x + 1, y + 1, float(z) + 1);
            }
            case kVector: {
                const uint8_t n = c.get<uint8_t>();
                float v[3] = {0, 0, 0};
                if (n < 2 || n > 3) break;
                for (int k = 0; k < n; ++k) v[k] = c.get<float>();
                return c.bad ? Value() : makeVector(in, v[0], v[1], v[2], n);
            }
            default: break;
        }
        c.bad = true;
        return Value();
    }

    // The type or a coordinate of an object. Only a path and a number are read: any other value could lead back here.
    Value entry(uint32_t node, const char* name) {
        const Value n = in.str(name);
        uint32_t k = findChild(t(), node, n);
        if (k == kNone) t().nodes[k = makeChild(t(), node, n)].asked = true;
        const std::string& d = t().nodes[k].data;
        return !d.empty() && (d[0] == char(kPath) || d[0] == char(kNumber)) ? at(k, 0, 0) : Value();
    }

    // Types that a file cannot ask for: their things belong to the engine.
    bool refused(int type) {
        const TypeInfo& ti = *in.prog.types[size_t(type)];
        if (type == in.prog.saveType || type == in.prog.ptrType || type == in.prog.filterType ||
            type == in.prog.pixlocType || type == in.prog.vectorType || type == in.prog.alistType)
            return true;
        const std::string& p = ti.path;
        return p == "/client" || p.rfind("/client/", 0) == 0 || p == "/list" || p == "/world" || p == "/atom" ||
               p == "/atom/movable";
    }

    Value object(uint32_t node) {
        if (auto it = r.objects.find(node); it != r.objects.end()) return it->second;
        const Value tv = entry(node, "type");
        const int type = pathType(tv);
        if (type < 0 || refused(type)) return Value();
        const TypeInfo& ti = *in.prog.types[size_t(type)];
        Value obj, arg;
        if (ti.atomKind == 1) {
            const Value x = entry(node, "x"), y = entry(node, "y"), z = entry(node, "z");
            Atom* at = in.turfAt(toI32(numOf(x)), toI32(numOf(y)), toI32(numOf(z)));
            if (!at) {
                st = in.raise(f, "bad loc");
                return Value();
            }
            obj = arg = Value::of(at);
            in.retypeTurf(at, type);
            in.applyPlan(obj, type);
        } else {
            obj = in.instantiate(type);
            if (isBuiltinType(in, type) && !iconIsIcon(in, obj) && ti.dirRule != 2)
                if (st = builtinConstruct(in, f, type, obj, {}, {}); st != Status::Ok) return Value();
            if (in.prog.typeByPath("/image") == type) imageDefaults(in, obj);
        }
        r.objects.emplace(node, obj);
        const SaveRef ref = t().ref(node);
        if (ProcInfo* p = hookOf(in, obj, "New")) {
            in.prog.code(*p);
            in.callFromNative(p, obj, {arg}, f.usr);
        }
        if (r.depth >= kMaxObjectDepth && !hookOf(in, obj, "Read"))
            r.later.emplace_back(obj, ref);
        else
            fill(obj, ref);
        return obj;
    }

    void fill(const Value& obj, SaveRef node) {
        if (!t().alive(node) || !obj.isHeap() || obj.datum()->deleted()) return;
        ++r.depth;
        if (ProcInfo* p = hookOf(in, obj, "Read")) {
            if (SaveStore* s = storeOf(in, sf)) { runIn(in, f, sf, *s, node, p, obj); }
        } else {
            vars(obj, node);
        }
        --r.depth;
    }

    // What the Read() every datum has does.
    void vars(const Value& obj, SaveRef node) {
        const std::vector<Value> names = in.varNames(obj.datum());
        for (const Value& nv : names) {
            if (st != Status::Ok || !t().alive(node) || obj.datum()->deleted()) return;
            const uint32_t k = findChild(t(), node.id, nv);
            if (k == kNone || t().nodes[k].data.empty() || !in.isSavedVar(obj, nv.str())) continue;
            const Value v = at(k, 0, 0);
            if (st == Status::Ok && !obj.datum()->deleted()) store(obj, nv.str(), v);
        }
    }

    void store(const Value& obj, const DmString* name, const Value& v) {
        const std::string_view n = name->view();
        Atom* a = in.atomOf(obj);
        if (iconIsIcon(in, obj) && n == "icon") {
            st = builtinConstruct(in, f, in.typeOf(obj), obj, {v}, {});
            return;
        }
        if (a && n == "contents") {
            if (!v.isList()) return;
            const std::vector<Value> items(v.list()->begin(), v.list()->end());
            if (a->tag() == Tag::Area) return in.areaContentsOp(a, true, items);
            for (const Value& e : items)
                if (Atom* m = in.atomOf(e);
                    m && m != a && (m->tag() == Tag::Obj || m->tag() == Tag::Mob) && !inside(a, m))
                    in.setLoc(m, a);
            return;
        }
        if (n == "filters" && v.isList() && (a || obj.tag() == Tag::Image)) {
            Value all = makeList(in);
            const std::vector<Value> items(v.list()->begin(), v.list()->end());
            for (const Value& e : items) {
                std::string error;
                if (e.isList()) all.list()->append(in.makeFilter(e.list(), error));
            }
            st = in.setField(f, obj, name, all);
            return;
        }
        st = in.setField(f, obj, name, v);
    }

    static bool inside(const Atom* a, const Atom* of) {
        for (const Atom* p = a; p; p = p->loc)
            if (p == of) return true;
        return false;
    }

    void finish() {
        while (!r.later.empty() && st == Status::Ok) {
            auto [obj, node] = r.later.back();
            r.later.pop_back();
            fill(obj, node);
        }
    }
};

// ---- ExportText ---------------------------------------------------------------------------------------

std::string quote(std::string_view s) {
    std::string b = "\"";
    for (char c : s) {
        if (c == '\n') {
            b += "\\n";
            continue;
        }
        if (c == '"' || c == '\\' || c == '[' || c == ']') b += '\\';
        b += c;
    }
    return b + "\"";
}

std::string base64(std::string_view d) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    auto b = [&](size_t i) { return uint32_t(uint8_t(d[i])); };
    for (size_t i = 0; i < d.size(); i += 3) {
        const uint32_t n = b(i) << 16 | (i + 1 < d.size() ? b(i + 1) << 8 : 0u) | (i + 2 < d.size() ? b(i + 2) : 0u);
        o += t[n >> 18 & 63];
        o += t[n >> 12 & 63];
        o += i + 1 < d.size() ? t[n >> 6 & 63] : '=';
        o += i + 2 < d.size() ? t[n & 63] : '=';
    }
    return o;
}

struct Exporter {
    SaveTree& t;
    std::string out;

    static bool plainChar(char c) { return std::isalnum(uint8_t(c)) || c == '_' || c == '.' || c == '/'; }

    void name(std::string_view s) {
        for (char c : s) {
            if (!plainChar(c)) out += '\\';
            out += c == '\n' ? 'n' : c;
        }
    }

    void number(float v) {
        char b[80];
        std::snprintf(b, sizeof b, "%.32g", double(v));
        out += b;
    }

    void file(std::string_view name, uint32_t crc, std::string_view bytes) {
        std::string head = "name=";
        for (char c : name) {
            char b[8];
            std::snprintf(b, sizeof b, plainChar(c) && c != '/' ? "%c" : "%%%02x", uint8_t(c));
            head += b;
        }
        const size_t dot = name.rfind('.');
        if (dot == std::string_view::npos || name.find('/', dot) != std::string_view::npos) {
            if (bytes.empty() || bytes.substr(0, 9) == std::string_view("\x10\0\0\0\1\4\2\0\0", 9))
                head += ";ext=.sav";
            else if (bytes.substr(0, 4) == "\x89PNG" || bytes.substr(0, 3) == "GIF" || bytes.substr(0, 2) == "\xff\xd8")
                head += ";ext=.dmi";
        }
        char b[80];
        std::snprintf(b, sizeof b, ";length=%zu;crc32=0x%x;encoding=base64", bytes.size(), crc);
        out += "filedata(\"" + head + b + "\",{\"\n";
        const std::string enc = base64(bytes);
        for (size_t i = 0; i < enc.size(); i += 76) out.append(enc, i, 76), out += '\n';
        out += "\"})";
    }

    void gap(bool first, bool wide, int tabs) {
        if (!first) out += ',';
        if (wide) out += '\n', out.append(size_t(tabs), '\t');
    }

    void value(Cursor& c, int tabs, int depth) {
        if (depth > kMaxListDepth + 8 || out.size() > kMaxText) c.bad = true;
        const uint8_t tag = c.get<uint8_t>();
        if (c.bad) return;
        switch (tag) {
            case kNull: out += "null"; return;
            case kText: out += quote(c.text(true)); return;
            case kFile: {
                const uint32_t n = c.get<uint32_t>(), crc = c.get<uint32_t>();
                c.take(1);
                const std::string_view name = c.text(false), bytes = c.take(n);
                if (!c.bad) file(name, crc, bytes);
                return;
            }
            case kPath: out += c.text(false); return;
            case kNumber: number(c.get<float>()); return;
            case kOldLook: {
                const uint8_t flags = c.get<uint8_t>();
                out += "appearance(";
                for (int k = 0; k < 8 && flags >> k; ++k) {
                    if (k) out += ',';
                    if (flags & 1 << k) value(c, 0, depth + 1);
                }
                out += ')';
                return;
            }
            case kObject: out += "object(" + quote(c.text(false)) + ")"; return;
            case kRepeat: {
                out += "object(" + quote(c.text(false)) + ",";
                out += std::to_string(c.get<uint32_t>()) + ")";
                return;
            }
            case kList: {
                out += "list(";
                bool assoc = false, first = true, more = true;
                while (more && !c.bad) {
                    const uint32_t n = c.get<uint32_t>();
                    more = c.get<uint8_t>() != 0;
                    if (!n && more) c.bad = true;
                    for (uint32_t k = 0; k < n && !c.bad; ++k) {
                        if (first || k) {
                            gap(first && !k, n > 10, tabs + 1);
                            value(c, tabs + 1, depth + 1);
                        }
                        if (assoc && !(more && k == n - 1)) {
                            out += " = ";
                            value(c, tabs + 1, depth + 1);
                        }
                    }
                    assoc = !assoc;
                    first = false;
                }
                out += ')';
                return;
            }
            case kAlist: {
                const uint32_t n = c.get<uint32_t>();
                out += "alist(";
                for (uint32_t k = 0; k < n && !c.bad; ++k) {
                    gap(!k, n > 10, tabs + 1);
                    value(c, tabs + 1, depth + 1);
                    out += " = ";
                    value(c, tabs + 1, depth + 1);
                }
                out += ')';
                return;
            }
            case kLook: {
                out += "mutable_appearance(";
                bool first = true;
                Cursor peek = c;
                const bool based = peek.get<uint8_t>() == kPath;
                if (based) peek.text(false);
                const uint32_t n = peek.get<uint32_t>();
                const bool wide = n > 5;
                if (based) {
                    gap(true, wide, tabs + 1);
                    out += "appearance = ";
                    first = false;
                    value(c, tabs, depth + 1);
                } else {
                    c.get<uint8_t>();
                }
                c.get<uint32_t>();
                for (uint32_t k = 0; k < n && !c.bad; ++k) {
                    if (!first) out += wide ? "," : ", ";
                    if (wide && !first) out += '\n', out.append(size_t(tabs) + 1, '\t');
                    first = false;
                    out += c.text(false);
                    out += " = ";
                    value(c, 0, depth + 1);
                }
                out += ')';
                return;
            }
            case kMatrix:
            case kVector: {
                const int n = tag == kMatrix ? 6 : c.get<uint8_t>();
                out += tag == kMatrix ? "matrix(" : "vector(";
                for (int k = 0; k < n && !c.bad; ++k) {
                    if (k) out += ',';
                    number(c.get<float>());
                }
                out += ')';
                return;
            }
            case kPixloc: {
                const float x = c.get<float>(), y = c.get<float>();
                out += "pixloc(";
                number(x + 1);
                out += ',';
                number(y + 1);
                out += ',' + std::to_string(c.get<uint16_t>() + 1) + ")";
                return;
            }
            default: c.bad = true;
        }
    }

    void values(uint32_t id, int tabs) {
        Cursor c{t.nodes[id].data};
        for (bool first = true; c.at < c.d.size() && !c.bad; first = false) {
            if (!first) out += ',';
            value(c, tabs, 0);
        }
    }

    void kids(uint32_t id, int tabs) {
        if (tabs > kMaxListDepth) return;
        for (uint32_t k : kidsInOrder(t, id)) {
            if (out.size() > kMaxText) return;
            out.append(size_t(tabs), '\t');
            name(t.nodes[k].name.str()->view());
            if (!t.nodes[k].data.empty()) {
                out += " = ";
                values(k, tabs);
            }
            out += '\n';
            kids(k, tabs + 1);
        }
    }

    void node(uint32_t id) {
        if (!t.nodes[id].data.empty()) {
            out += ". = ";
            values(id, 0);
        }
        out += '\n';
        kids(id, 0);
    }
};

// ---- ImportText ---------------------------------------------------------------------------------------

struct Importer {
    Interp& in;
    SaveTree& t;
    std::string_view s;
    Features has;
    size_t i = 0;
    int line = 0, depth = 0;
    std::string error;
    bool failed = false;

    bool fail(std::string what) {
        if (!failed) {
            failed = true;
            size_t e = i;
            while (e < s.size() && (std::isalnum(uint8_t(s[e])) || s[e] == '_')) ++e;
            const std::string at = i >= s.size() ? "end of file" : std::string(s.substr(i, std::max<size_t>(e - i, 1)));
            error = "BYOND Error: failed to parse savefile text at line " + std::to_string(line) + " (reading '" + at +
                    "'): " + what;
        }
        return false;
    }

    // Blanks and comments; line ends too inside brackets.
    void blanks(bool lines) {
        while (i < s.size()) {
            const char c = s[i];
            if (c == ' ' || c == '\t' || c == '\r') {
                ++i;
            } else if (c == '\n' && lines) {
                ++line;
                ++i;
            } else if (s.compare(i, 2, "//") == 0) {
                while (i < s.size() && s[i] != '\n') ++i;
            } else if (s.compare(i, 2, "/*") == 0) {
                const size_t e = std::min(s.find("*/", i + 2), s.size());
                line += int(std::count(s.begin() + long(i), s.begin() + long(e), '\n'));
                i = std::min(e + 2, s.size());
            } else {
                return;
            }
        }
    }

    bool take(char c) {
        blanks(true);
        if (i >= s.size() || s[i] != c) return fail(std::string("expecting ") + c);
        ++i;
        return true;
    }
    bool sees(char c) {
        blanks(true);
        return i < s.size() && s[i] == c;
    }

    bool text(std::string& out) {
        if (s.compare(i, 2, "{\"") == 0) {
            const size_t e = s.find("\"}", i + 2);
            if (e == std::string_view::npos) return fail("");
            out = s.substr(i + 2, e - i - 2);
            line += int(std::count(out.begin(), out.end(), '\n'));
            i = e + 2;
            return true;
        }
        if (i >= s.size() || s[i] != '"') return fail("");
        for (++i; i < s.size() && s[i] != '\n'; ++i) {
            if (s[i] == '"') {
                ++i;
                return true;
            }
            if (s[i] == '\\' && i + 1 < s.size()) {
                const char c = s[++i];
                if (c == 'n')
                    out += '\n';
                else if (c == 't')
                    out += '\t';
                else if (std::strchr("\"\\[]", c))
                    out += c;
                else
                    out += '\\', out += c;
                continue;
            }
            out += s[i];
        }
        return fail("unterminated text (expecting \")");
    }

    std::string_view word() {
        size_t e = i;
        while (e < s.size() && (std::isalnum(uint8_t(s[e])) || s[e] == '_')) ++e;
        return s.substr(i, e - i);
    }

    bool number(float& v) {
        blanks(true);
        const size_t d = i < s.size() && s[i] == '-' ? i + 1 : i;
        const bool digit = d < s.size() && std::isdigit(uint8_t(s[d]));
        const std::string_view w = word();
        if (!digit && w != "inf" && w != "infinity" && w != "nan") return fail("expecting num");
        if (w == "nan") {
            i += 3;
            v = NAN;
            return true;
        }
        const std::string part(s.substr(i, 64));
        if (const size_t e = part.find(".#INF"); digit && e != std::string::npos && word().size() == e) {
            i += e + 5;
            v = INFINITY;
            return true;
        }
        char* end = nullptr;
        v = float(std::strtod(part.c_str(), &end));
        i += size_t(end - part.c_str());
        return true;
    }

    bool numbers(std::string& out, int least, int most, int& n) {
        for (n = 0;; ++n) {
            float v;
            if (n == most) return fail("expecting )");
            if (!number(v)) return false;
            put(out, v);
            if (sees(')')) break;
            if (!take(',')) return false;
        }
        ++i;
        return ++n >= least || fail("expecting ,");
    }

    bool fileData(std::string& out) {
        std::string head, enc;
        blanks(true);
        if (!text(head) || !take(',')) return false;
        blanks(true);
        if (!text(enc) || !take(')')) return false;
        std::string name, crc;
        size_t length = SIZE_MAX;
        for (size_t a = 0; a < head.size();) {
            const size_t e = std::min(head.find(';', a), head.size());
            const std::string part = head.substr(a, e - a);
            const size_t eq = part.find('=');
            const std::string key = part.substr(0, eq), val = eq == std::string::npos ? "" : part.substr(eq + 1);
            if (key == "name") {
                for (size_t k = 0; k < val.size(); ++k) {
                    if (val[k] == '%' && k + 2 < val.size()) {
                        name += char(std::strtoul(val.substr(k + 1, 2).c_str(), nullptr, 16));
                        k += 2;
                    } else {
                        name += val[k];
                    }
                }
            } else if (key == "length") {
                length = size_t(std::strtoull(val.c_str(), nullptr, 10));
            } else if (key == "crc32") {
                crc = val;
            }
            a = e + 1;
        }
        if (head.empty()) return fail("");
        std::string bytes;
        uint32_t acc = 0;
        int bits = 0;
        for (char c : enc) {
            const char* set = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
            const char* p = c ? std::strchr(set, c) : nullptr;
            if (!p) continue;
            acc = acc << 6 | uint32_t(p - set);
            if ((bits += 6) >= 8) bytes += char(acc >> (bits -= 8) & 255);
        }
        if (bytes.size() > length) bytes.resize(length);
        if (!crc.empty() && uint32_t(std::strtoul(crc.c_str(), nullptr, 16)) != resCrc(bytes)) {
            in.logLine("BUG: bad checksum in base64 parser");
            return fail("expecting )");
        }
        putFile(out, name, bytes, fileKind(name));
        return true;
    }

    // list(...) or alist(...): the items are laid out again the way the writer does it.
    bool items(std::string& out, bool alist) {
        struct Item {
            std::string key, val;
            bool assoc = false;
        };
        std::vector<Item> all;
        bool ok = true;
        while (!sees(')')) {
            Item e;
            ok = value(e.key);
            if (ok && sees('=')) {
                ++i;
                e.assoc = true;
                blanks(true);
                ok = value(e.val);
            }
            if (e.key.empty()) break;
            if (e.assoc && e.val.empty()) e.val = std::string(1, char(kNull));
            all.push_back(std::move(e));
            if (!ok) break;
            if (sees(',')) {
                ++i;
                continue;
            }
            if (!sees(')')) {
                ok = fail("expecting )");
                break;
            }
        }
        if (ok) ++i;
        if (alist) {
            needs(t, kNewest, kAlistBuild);
            out += char(kAlist);
            put(out, uint32_t(all.size()));
            for (Item& e : all) out += e.key, out += e.assoc ? e.val : std::string(1, char(kNull));
            return ok;
        }
        out += char(kList);
        size_t k = 0;
        for (bool inAssoc = false, first = true;; inAssoc = !inAssoc, first = false) {
            size_t e = first ? k : k + 1;
            while (e < all.size() && all[e].assoc == inAssoc) ++e;
            const bool more = e < all.size();
            const size_t end = more ? e + 1 : e;
            put(out, uint32_t(end - k));
            out += char(more);
            for (size_t q = k; q < end; ++q) {
                if (first || q > k) out += all[q].key;
                if (inAssoc && !(more && q == end - 1)) out += all[q].val;
            }
            if (!more) break;
            k = e;
        }
        return ok;
    }

    bool lookText(std::string& out, bool old) {
        if (old) {
            std::string body;
            uint8_t flags = 0;
            for (int k = 0; k < 8; ++k) {
                if (sees(')')) break;
                if (!sees(',')) {
                    if (!value(body)) return false;
                    flags |= uint8_t(1 << k);
                }
                if (!sees(',')) break;
                ++i;
            }
            if (!take(')')) return false;
            out += char(kOldLook);
            out += char(flags);
            out += body;
            return true;
        }
        std::string base(1, char(kNull)), body;
        uint32_t n = 0;
        while (!sees(')')) {
            const std::string name(word());
            if (name.empty()) return fail("");
            i += name.size();
            if (!take('=')) return false;
            blanks(true);
            std::string v;
            if (!value(v)) return false;
            if (name == "appearance") {
                if (uint8_t(v[0]) == kPath) base = v;
            } else {
                putText(body, name, false);
                body += v;
                ++n;
            }
            if (!sees(',')) break;
            ++i;
        }
        if (!take(')')) return false;
        needs(t, 515);
        out += char(kLook);
        out += base;
        put(out, n);
        out += body;
        return true;
    }

    // On a failure `out` keeps what a list had so far.
    bool value(std::string& out) {
        if (depth >= kMaxListDepth) return fail("");
        ++depth;
        const bool ok = one(out);
        --depth;
        return ok;
    }

    bool one(std::string& out) {
        blanks(depth > 1);
        if (i >= s.size()) return fail("");
        const char c = s[i];
        if (c == '"' || s.compare(i, 2, "{\"") == 0) {
            std::string v;
            const bool ok = text(v);
            out += char(kText);
            putText(out, v, true);
            return ok;
        }
        if (c == '/') {
            size_t e = i;
            while (e < s.size() && (std::isalnum(uint8_t(s[e])) || s[e] == '_' || s[e] == '/')) ++e;
            out += char(kPath);
            putText(out, s.substr(i, e - i), false);
            i = e;
            return true;
        }
        const std::string w(word());
        if (std::isdigit(uint8_t(c)) || (c == '-' && i + 1 < s.size() && std::isdigit(uint8_t(s[i + 1]))) ||
            w == "inf" || w == "infinity" || w == "nan") {
            float v;
            if (!number(v)) return false;
            if (std::isnan(v))
                out += char(kNull);
            else
                putNumber(out, v);
            return true;
        }
        if (w == "null") {
            i += 4;
            out += char(kNull);
            return true;
        }
        const size_t open = i + w.size();
        if (w.empty()) return fail(c == '-' || c == '+' ? "expecting ;" : "");
        if (open >= s.size() || s[open] != '(') return fail("expecting ;");
        auto enter = [&] { i = open + 1; };
        if (w == "list" || w == "alist") {
            enter();
            return items(out, w == "alist" && has.exact);
        }
        if (w == "object") {
            enter();
            std::string path;
            blanks(true);
            if (sees('"')) {
                if (!text(path)) return false;
            } else {
                path = word();
                if (path.empty()) return fail("");
                i += path.size();
            }
            float at = -1;
            if (sees(',')) {
                ++i;
                if (!number(at)) return false;
            }
            if (!take(')')) return false;
            out += char(at >= 0 ? kRepeat : kObject);
            putText(out, path, false);
            if (at >= 0) put(out, uint32_t(std::min(at, 4e9f)));
            return true;
        }
        if (w == "filedata") {
            enter();
            return fileData(out);
        }
        if (w == "vector" || w == "pixloc" || w == "mutable_appearance") {
            enter();
            blanks(true);
            if (w == "mutable_appearance" ? !has.look : !has.exact) return fail("savefile version cannot support " + w);
            if (w == "mutable_appearance") return lookText(out, false);
            std::string v;
            int n;
            if (w == "vector") {
                if (!numbers(v, 1, 3, n)) return false;
                if (n < 2) return fail("bad vector size");
                needs(t, kNewest, kVectorBuild);
                out += char(kVector);
                out += char(n);
                out += v;
                return true;
            }
            if (!numbers(v, 3, 3, n)) return false;
            float p[3];
            std::memcpy(p, v.data(), sizeof p);
            out += char(kPixloc);
            put(out, p[0] - 1);
            put(out, p[1] - 1);
            put(out, uint16_t(std::clamp(p[2] - 1, 0.0f, 65535.0f)));
            needs(t, kNewest, kVectorBuild);
            return true;
        }
        if (w == "matrix") {
            enter();
            std::string v;
            int n;
            if (!numbers(v, 6, 6, n)) return false;
            if (has.look) {
                needs(t, 515);
                out += char(kMatrix);
                out += v;
                return true;
            }
            out += char(kList);
            put(out, uint32_t(6));
            out += '\0';
            for (size_t k = 0; k < 6; ++k) out += char(kNumber), out.append(v, k * 4, 4);
            return true;
        }
        if (w == "appearance") {
            enter();
            return lookText(out, true);
        }
        return fail("expecting ;");
    }

    uint32_t entryName(uint32_t under) {
        std::string path;
        uint32_t at = under;
        auto step = [&] {
            if (path == "..")
                at = at == kRoot ? kRoot : t.nodes[at].parent;
            else if (!path.empty() && path != ".")
                at = makeChild(t, at, in.str(path));
            path.clear();
        };
        for (; i < s.size() && !std::strchr(" \t\r\n;", s[i]); ++i) {
            if (s[i] == '/') {
                step();
                continue;
            }
            if (s[i] == '\\' && i + 1 < s.size()) {
                ++i;
                path += s[i] == 'n' ? '\n' : s[i];
                continue;
            }
            path += s[i];
        }
        step();
        return at;
    }

    bool run(uint32_t root) {
        struct Level {
            size_t indent;
            uint32_t node;
        };
        std::vector<Level> levels;
        uint32_t last = root;
        size_t from = 0;
        bool newLine = true;
        while (true) {
            if (newLine) from = i;
            blanks(false);
            if (i >= s.size()) return true;
            if (s[i] == '\n' || s[i] == ';') {
                newLine = s[i] == '\n';
                line += newLine;
                ++i;
                continue;
            }
            if (newLine || levels.empty()) {
                const size_t indent = newLine ? i - from : 0;
                if (levels.empty() || indent > levels.back().indent) {
                    levels.push_back({indent, last});
                } else {
                    while (levels.size() > 1 && levels.back().indent > indent) levels.pop_back();
                    if (levels.back().indent != indent) return fail("inconsistent indentation");
                }
                newLine = false;
            }
            if (std::strchr("\"'(){}[],=", s[i])) return fail("");
            last = entryName(levels.back().node);
            blanks(false);
            if (i < s.size() && s[i] == '=') {
                ++i;
                std::string data;
                bool ok;
                do {
                    blanks(false);
                    ok = value(data);
                    blanks(false);
                } while (ok && i < s.size() && s[i] == ',' && ++i);
                clearValue(t, last);
                t.nodes[last].data = std::move(data);
                if (!ok) return false;
            }
            if (i < s.size() && s[i] != '\n' && s[i] != ';') return fail("expecting ;");
        }
    }
};

// ---- F.dir --------------------------------------------------------------------------------------------

std::vector<Value> dirNames(const SaveTree& t, uint32_t id) {
    std::vector<Value> out;
    for (uint32_t k : t.nodes[id].kids)
        if (!dotName(t.nodes[k].name)) out.push_back(t.nodes[k].name);
    std::sort(out.begin(), out.end(), [](const Value& a, const Value& b) { return a.str()->id() < b.str()->id(); });
    return out;
}

// What the world did to the list F.dir gave is done to the directory.
void syncDir(Interp& in, SaveStore& s) {
    if (!s.dirView.isList() || !s.tree || !s.tree->alive(s.dirNode)) return;
    const List* l = s.dirView.list();
    if (l->size() == s.dirNames.size() && std::equal(l->begin(), l->end(), s.dirNames.begin(),
                                                     [](const Value& a, const Value& b) { return a.identical(b); }))
        return;
    std::unordered_map<uint64_t, int> now;
    for (const Value& e : *l)
        if (e.isString() && !e.str()->view().empty()) now.emplace(e.bits(), 0);
    if (!s.tree->readOnly) {
        for (const Value& e : s.dirNames)
            if (!now.count(e.bits()))
                if (const uint32_t k = findChild(*s.tree, s.dirNode.id, e); k != kNone) removeNode(*s.tree, k);
        const std::vector<Value> names(l->begin(), l->end());
        for (const Value& e : names)
            if (now.count(e.bits())) resolve(in, *s.tree, s.dirNode.id, e.str()->view(), Find::Make);
        changed(in, s.tree);
    }
    s.dirNames.assign(l->begin(), l->end());
}

void showDir(SaveStore& s) {
    if (!s.dirView.isList() || !s.tree || !s.tree->alive(s.dirNode)) return;
    s.dirNames = dirNames(*s.tree, s.dirNode.id);
    List* l = s.dirView.list();
    if (l->size() == s.dirNames.size() && std::equal(l->begin(), l->end(), s.dirNames.begin(),
                                                     [](const Value& a, const Value& b) { return a.identical(b); }))
        return;
    l->resize(0);
    for (const Value& n : s.dirNames) l->append(n);
}

// The store behind a /savefile, its directory up to date and its cwd a node that is there.
SaveStore* openStore(Interp& in, const Value& v) {
    SaveStore* s = storeOf(in, v);
    if (!s || !s->tree) return s;
    syncDir(in, *s);
    if (!s->tree->alive(s->cwd)) s->cwd = s->tree->ref(kRoot), s->pos = 0;
    return s;
}

struct Guarded {  // the `<<` or `>>` under way ends with the outermost one
    Interp& in;
    Value sf;
    bool outer;
    ~Guarded() {
        SaveStore* s = outer ? storeOf(in, sf) : nullptr;
        if (s) s->writing = nullptr, s->reading = nullptr;
    }
};

// `<<` into a node: over what it holds, or after it.
Status writeTo(Interp& in, Frame& f, const Value& sf, SaveStore& s, uint32_t node, const Value& v, bool append) {
    if (s.tree->readOnly) return in.raise(f, "savefile is read-only");
    SaveWriting own;
    Guarded g{in, sf, !s.writing};
    if (!s.writing) s.writing = &own;
    Writer w{in, f, sf, *s.writing, s.tree};
    w.entry(node, v, append);
    changed(in, w.tree);
    if (SaveStore* now = storeOf(in, sf)) showDir(*now);
    return w.st;
}

Status readFrom(Interp& in, Frame& f, const Value& sf, SaveStore& s, uint32_t node, size_t& at, Value& out) {
    out = Value();
    if (at >= s.tree->nodes[node].data.size()) return Status::Ok;
    SaveReading own;
    Guarded g{in, sf, !s.reading};
    if (!s.reading) s.reading = &own;
    Reader r{in, f, sf, *s.reading, s.tree};
    const std::string data = s.tree->nodes[node].data;
    Cursor c{data, at};
    try {
        out = r.value(c, node, 0);
        if (g.outer) r.finish();
    } catch (const std::length_error&) { in.logLine("BUG: Maximum number of user types exceeded (16777215)!"); }
    at = c.bad ? data.size() : c.at;
    return r.st;
}

Status closed(Interp& in, Frame& f) { return in.raise(f, "bad savefile or list"); }

uint16_t versionOf(const Value& v) {
    return v.isNumber() && v.num() > 0 ? uint16_t(std::min(v.num(), 65535.0f)) : uint16_t(0);
}

std::string fileKey(const std::string& path) {
    std::error_code ec;
    return fs::absolute(path, ec).lexically_normal().string();
}

}  // namespace

SaveTree::SaveTree() {
    nodes.emplace_back();
    nodes[0].serial = ++serials;
}

// The same bytes are the same file, under the name it was first copied by.
Value copiedFile(Interp& in, const Value& file) {
    std::vector<uint8_t> bytes;
    if (in.givenName(file) || !fileBytesOf(in, file, bytes) || bytes.empty()) return file;
    const std::string_view data(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const uint64_t key = uint64_t(resCrc(data)) << 32 | uint32_t(data.size());
    if (auto it = in.savedFiles.find(key); it != in.savedFiles.end()) return it->second;
    const Value out = keptFile(in, in.filePath(file), key, data);
    return out.isNull() ? file : out;
}

// ---- the surface --------------------------------------------------------------------------------------

Status saveConstruct(Interp& in, Frame& f, const Value& obj, const std::vector<Value>& pos) {
    static uint32_t temps = 0;
    const Value from = pos.empty() ? Value() : pos[0];
    std::vector<uint8_t> bytes;
    bool inside = false;  // opened from a file's bytes, not on the file
    std::string path;
    if (in.prog.isResource(from) || in.givenName(from)) {
        inside = fileBytesOf(in, from, bytes);
    } else if (!from.isNull()) {
        path = in.toText(from);
        std::replace(path.begin(), path.end(), '\\', '/');
        if (Status st = in.checkDisk(f, path); st != Status::Ok) return st;
        std::error_code ec;
        const std::string home = fs::current_path(ec).string() + "/";
        if (path.size() > home.size() && path.compare(0, home.size(), home) == 0) path.erase(0, home.size());
    }
    auto fresh = [&] {
        auto t = std::make_shared<SaveTree>();
        if (in.prog.dmb.header.minVersion < int(kNewest)) t->version = uint16_t(in.prog.dmb.header.minVersion);
        return t;
    };
    SaveStore s;
    if (!path.empty() && diskEnabled() && path.find('\0') == std::string::npos) {
        const std::string key = fileKey(path);
        std::weak_ptr<SaveTree>& open = in.saveTrees[key];
        s.tree = open.lock();
        std::error_code ec;
        if (!s.tree && !fs::is_directory(path, ec)) {
            s.tree = fresh();
            s.tree->disk = key;
            open = s.tree;
            const uintmax_t size = fs::file_size(path, ec);
            std::string data;
            const bool there = !ec, read = there && size <= kMaxFile && readFileText(path, data);
            if (there && (!read || !loadBytes(in, *s.tree, data))) {
                in.logLine("BUG: Corrupt or invalid savefile '" + path + "'");
                *s.tree = SaveTree();
                s.tree->readOnly = true;
            } else if (!there) {
                if (fs::path(key).has_parent_path()) fs::create_directories(fs::path(key).parent_path(), ec);
                changed(in, s.tree);
            }
        }
    }
    if (!s.tree) s.tree = fresh();
    if (inside && !loadBytes(in, *s.tree, {reinterpret_cast<const char*>(bytes.data()), bytes.size()})) {
        in.logLine("BUG: Corrupt or invalid savefile '" + in.toText(from) + "'");
        *s.tree = SaveTree();
        s.tree->readOnly = true;
    }
    if (path.empty()) {
        char name[16];
        std::snprintf(name, sizeof name, "%08X", ++temps * 2654435761u);
        path = name;
    }
    s.path = path;
    s.cwd = s.tree->ref(kRoot);
    Datum* d = obj.datum();
    in.savefiles[d] = std::move(s);
    if (const uint16_t sl = d->type()->slotOf(in.heap.strings().find("name")); sl != ObjType::kNoSlot)
        d->set(sl, in.str(path));
    return Status::Ok;
}

bool saveIndex(Interp& in, const Value& sf, const Value& key, Value& out) {
    if (!key.isNumber()) return false;
    out = Value();
    SaveStore* s = openStore(in, sf);
    if (!s || !s->tree) return true;
    const std::vector<Value> names = dirNames(*s->tree, s->cwd.id);
    const float n = key.num();
    if (n >= 1 && n < float(names.size()) + 1) out = names[size_t(n) - 1];
    return true;
}

Status saveRead(Interp& in, Frame& f, const Value& sf, const std::string& key, Value& out) {
    out = Value();
    SaveStore* s = openStore(in, sf);
    if (!s) return Status::Ok;
    if (!s->tree) return closed(in, f);
    const uint32_t node = resolve(in, *s->tree, s->cwd.id, key, Find::Ask);
    size_t at = 0;
    return readFrom(in, f, sf, *s, node, at, out);
}

Status saveWrite(Interp& in, Frame& f, const Value& sf, const std::string& key, const Value& v) {
    SaveStore* s = openStore(in, sf);
    if (!s) return Status::Ok;
    if (!s->tree) return closed(in, f);
    if (s->tree->readOnly) return in.raise(f, "savefile is read-only");
    return writeTo(in, f, sf, *s, resolve(in, *s->tree, s->cwd.id, key, Find::Make), v, false);
}

Status saveReadNext(Interp& in, Frame& f, const Value& sf, Value& out) {
    out = Value();
    SaveStore* s = openStore(in, sf);
    if (!s) return Status::Ok;
    if (!s->tree) return closed(in, f);
    const SaveRef cwd = s->cwd;
    size_t at = s->toRead ? s->pos : 0;
    s->toRead = true;
    const Status st = readFrom(in, f, sf, *s, cwd.id, at, out);
    s = storeOf(in, sf);
    if (s && s->cwd.serial == cwd.serial) s->pos = at;
    return st;
}

Status saveWriteNext(Interp& in, Frame& f, const Value& sf, const Value& v) {
    SaveStore* s = openStore(in, sf);
    if (!s) return Status::Ok;
    if (!s->tree) return closed(in, f);
    const SaveRef cwd = s->cwd;
    const bool append = !s->toRead && s->pos == s->tree->nodes[cwd.id].data.size();
    s->toRead = false;
    const std::shared_ptr<SaveTree> tree = s->tree;
    const Status st = writeTo(in, f, sf, *s, cwd.id, v, append);
    s = storeOf(in, sf);
    if (s && s->cwd.serial == cwd.serial && tree->alive(cwd)) s->pos = tree->nodes[cwd.id].data.size();
    return st;
}

bool saveGetVar(Interp& in, const Value& recv, std::string_view name, Value& out) {
    SaveStore* s = openStore(in, recv);
    if (!s || !s->tree) return false;
    if (name == "cd") {
        out = in.str(pathOf(*s->tree, s->cwd.id));
    } else if (name == "dir") {
        if (!s->dirView.isList()) s->dirView = makeList(in);
        s->dirNode = s->cwd;
        showDir(*s);
        out = s->dirView;
    } else if (name == "eof") {
        out = Value::number(s->pos >= s->tree->nodes[s->cwd.id].data.size());
    } else if (name == "byond_version") {
        out = Value::number(s->tree->version);
    } else if (name == "byond_build") {
        out = Value::number(s->tree->build);
    } else {
        return false;
    }
    return true;
}

bool saveSetVar(Interp& in, const Value& recv, std::string_view name, const Value& v) {
    SaveStore* s = openStore(in, recv);
    if (!s || !s->tree) return false;
    SaveTree& t = *s->tree;
    if (name == "cd") {
        const std::string to = v.isNull() ? std::string() : in.toText(v);
        s->cwd = t.ref(resolve(in, t, s->cwd.id, to, Find::Ask));
        s->pos = 0;
        return true;
    }
    if (name == "eof") {
        const float n = numOf(v);
        if (n < 0 && !t.readOnly) {
            clearValue(t, s->cwd.id);
            changed(in, s->tree);
        }
        s->pos = n == 0 ? 0 : t.nodes[s->cwd.id].data.size();
        return true;
    }
    if (name == "byond_version" || name == "byond_build") {
        (name == "byond_version" ? t.version : t.build) = versionOf(v);
        changed(in, s->tree);
        return true;
    }
    return name == "dir";  // the list it gave has been changed in place
}

Status saveMethod(Interp& in, Frame& f, const Value& recv, const std::string& name, std::vector<Value>& args,
                  Value& out, bool& handled) {
    SaveStore* s = openStore(in, recv);
    handled = s != nullptr;
    out = Value();
    if (!s) return Status::Ok;
    if (!s->tree) return closed(in, f);
    SaveTree& t = *s->tree;
    const std::string where = args.empty() || args[0].isNull() ? std::string() : in.toText(args[0]);
    if (name == "ExportText") {
        Exporter e{t, {}};
        if (const uint32_t node = resolve(in, t, s->cwd.id, where, Find::Only); node != kNone) e.node(node);
        if (args.size() < 2 || args[1].isNull()) {
            out = in.str(e.out);
            return Status::Ok;
        }
        const std::string dst = in.toText(args[1]);
        if (Status st = in.checkDisk(f, dst); st != Status::Ok) return st;
        std::error_code ec;
        if (fs::path(dst).has_parent_path()) fs::create_directories(fs::path(dst).parent_path(), ec);
        std::ofstream o(dst, std::ios::binary | std::ios::app);
        o << e.out;
    } else if (name == "ImportText") {
        if (args.size() < 2) return Status::Ok;
        if (t.readOnly) return in.raise(f, "savefile is read-only");
        std::string text;
        if (in.isFileValue(args[1]) || in.prog.isResource(args[1])) {
            if (in.isFileValue(args[1]))
                if (Status st = in.checkDisk(f, in.filePath(args[1])); st != Status::Ok) return st;
            std::vector<uint8_t> bytes;
            if (fileBytesOf(in, args[1], bytes)) text.assign(bytes.begin(), bytes.end());
        } else {
            text = in.toText(args[1]);
        }
        Importer p{in, t, text, featuresOf(in, t), 0, 0, 0, {}, false};
        const bool ok = p.run(resolve(in, t, s->cwd.id, where, Find::Make));
        if (!ok) in.logLine(p.error);
        changed(in, s->tree);
        showDir(*s);
        out = Value::number(ok);
    } else if (name == "Flush") {
        if (t.dirty) writeDisk(t);
    } else if (name == "Lock" || name == "Unlock") {
        out = Value::number(1);
    } else {
        handled = false;
    }
    return Status::Ok;
}

bool saveHook(Interp& in, Frame& f, const Value& src, const DmString* name, const std::vector<Value>& args,
              Status& st) {
    const bool write = name->view() == "Write";
    if (!write && name->view() != "Read") return false;
    if (!src.isHeap() || src.isString() || src.isList() || storeOf(in, src) || src.tag() == Tag::Client) return false;
    const Value sf = args.empty() ? Value() : args[0];
    SaveStore* s = openStore(in, sf);
    if (!s) {
        st = in.raise(f, "bad file");
        return true;
    }
    if (!s->tree) {
        st = closed(in, f);
        return true;
    }
    if (write) {
        if (s->tree->readOnly) {
            st = in.raise(f, "savefile is read-only");
            return true;
        }
        SaveWriting own;
        Guarded g{in, sf, !s->writing};
        if (g.outer) own.objects.emplace(src.datum(), s->cwd), s->writing = &own;
        Writer w{in, f, sf, *s->writing, s->tree};
        w.vars(src, s->cwd);
        changed(in, w.tree);
        st = w.st;
    } else {
        SaveReading own;
        Guarded g{in, sf, !s->reading};
        if (g.outer) own.objects.emplace(s->cwd.id, src), s->reading = &own;
        Reader r{in, f, sf, *s->reading, s->tree};
        try {
            r.vars(src, s->cwd);
            if (g.outer) r.finish();
        } catch (const std::length_error&) { in.logLine("BUG: Maximum number of user types exceeded (16777215)!"); }
        st = r.st;
    }
    return true;
}

void saveSync(Interp& in) {
    if (in.saveDirty.empty()) return;
    std::vector<std::shared_ptr<SaveTree>> all;
    all.swap(in.saveDirty);
    for (const auto& t : all)
        if (t->dirty) writeDisk(*t);
}

void saveClosed(Interp& in, const Datum* d) {
    auto it = in.savefiles.find(d);
    if (it == in.savefiles.end()) return;
    const std::shared_ptr<SaveTree> tree = std::move(it->second.tree);
    in.savefiles.erase(it);
    if (!tree || tree->disk.empty()) return;
    if (tree->dirty) saveSync(in);
    if (tree.use_count() == 1) in.saveTrees.erase(tree->disk);
}

void saveForget(Interp& in, const std::string& path) {
    if (in.savefiles.empty()) return;
    const std::string key = fileKey(path);
    for (auto& [d, s] : in.savefiles)
        if (s.tree && s.tree->disk == key) s.tree->dirty = false, s.tree->disk.clear(), s.tree = nullptr;
    in.saveTrees.erase(key);
}

bool pictureName(std::string_view name) {
    const uint8_t k = fileKind(name);
    return k == 3 || k == 5 || k == 6 || k == 11 || k == 13;
}

// A BLOB of a /database: the CRC of all that follows it, the resource's id and kind, 0xff, and its bytes.
std::string blobOf(Interp& in, const Value& file) {
    std::vector<uint8_t> bytes;
    if (!fileBytesOf(in, file, bytes)) return {};
    const std::string_view data(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    const dmb::RscResource* r = in.prog.resourceOf(file);
    const std::string name = r ? r->name : in.isFileValue(file) ? in.filePath(file) : "";
    std::string rest, out;
    put(rest, resCrc(data));
    rest += char(fileKind(name));
    rest += '\xff';
    rest += data;
    put(out, resCrc(rest));
    return out + rest;
}

// The file in a BLOB, null when it was not written as one.
Value fileOfBlob(Interp& in, std::string_view blob) {
    Cursor c{blob};
    const uint32_t sum = c.get<uint32_t>(), id = c.get<uint32_t>();
    c.take(2);
    if (c.bad || resCrc(blob.substr(4)) != sum || resCrc(blob.substr(10)) != id) return Value();
    return fileFrom(in, "", id, blob.substr(10));
}

}  // namespace within::vm
