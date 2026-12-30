#include "icon.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <malloc.h>
#include <sstream>
#include <utility>

#include "png.h"

namespace within::vm::icon {

namespace {
std::vector<Cell*>& hotList() {
    static std::vector<Cell*> list;
    return list;
}
// Cells kept raw between operations before packExcess() packs them: a loop that reads a sprite pixel by pixel
// across many calls pays the unpacking once.
constexpr size_t kMaxHot = 1024;
}  // namespace

// Representations: packed (packed_ only); hot and clean (both, px_ equal to packed_); hot and written (px_ only);
// raw and cold (px_ only, more than 256 colours, noPack_). A hot cell is on hotList().
Cell::Cell(int w_, int h_) : w(w_), h(h_), px_(size_t(w_) * size_t(h_) * 4, 0), dirty_(true) { markHot(); }

Cell::Cell(const Cell& o) : w(o.w), h(o.h), noPack_(o.noPack_) {
    if (o.dirty_ || o.packed_.empty()) {
        px_ = o.px_;
        dirty_ = o.dirty_;
        if (o.hot_) markHot();
    } else {
        packed_ = o.packed_;  // a clean cell copies as its packed form
    }
}

Cell::Cell(Cell&& o) noexcept
    : w(o.w), h(o.h), px_(std::move(o.px_)), packed_(std::move(o.packed_)), dirty_(o.dirty_), noPack_(o.noPack_) {
    bool wasHot = o.hot_;
    o.unmarkHot();
    o.px_.clear();
    o.packed_.clear();
    if (wasHot) markHot();
}

Cell& Cell::operator=(const Cell& o) {
    if (this == &o) return *this;
    unmarkHot();
    Cell tmp(o);
    *this = std::move(tmp);
    return *this;
}

Cell& Cell::operator=(Cell&& o) noexcept {
    if (this == &o) return *this;
    unmarkHot();
    w = o.w;
    h = o.h;
    px_ = std::move(o.px_);
    packed_ = std::move(o.packed_);
    dirty_ = o.dirty_;
    noPack_ = o.noPack_;
    bool wasHot = o.hot_;
    o.unmarkHot();
    o.px_.clear();
    o.packed_.clear();
    if (wasHot) markHot();
    return *this;
}

Cell::~Cell() { unmarkHot(); }

void Cell::markHot() const {
    if (hot_) return;
    hot_ = true;
    hotList().push_back(const_cast<Cell*>(this));
}

void Cell::unmarkHot() const {
    if (!hot_) return;
    hot_ = false;
    std::vector<Cell*>& l = hotList();
    for (size_t i = l.size(); i-- > 0;)
        if (l[i] == this) {
            l[i] = l.back();
            l.pop_back();
            return;
        }
}

void Cell::packHot() {
    std::vector<Cell*> now;
    now.swap(hotList());
    for (Cell* c : now) c->hot_ = false;
    for (Cell* c : now) c->pack();
}

void Cell::packExcess() {
    if (hotList().size() > kMaxHot) packHot();
}

size_t Cell::heapBytes() const {
    size_t n = 0;
    if (px_.data()) n += malloc_usable_size(const_cast<uint8_t*>(px_.data())) + 8;
    if (packed_.data()) n += malloc_usable_size(const_cast<uint8_t*>(packed_.data())) + 8;
    return n;
}

// Packed form: u16 colour count, that many RGBA colours, then one index per pixel at the fewest bits that hold
// the count (none for a single colour), least significant bits first.
namespace {
int bitsFor(size_t colours) { return colours <= 1 ? 0 : colours <= 2 ? 1 : colours <= 4 ? 2 : colours <= 16 ? 4 : 8; }
}  // namespace

void Cell::pack() {
    unmarkHot();
    if (px_.empty()) return;
    if (!dirty_) {  // read since it was packed, or raw for good: nothing to recompress
        if (!packed_.empty()) std::vector<uint8_t>().swap(px_);
        return;
    }
    const size_t n = size_t(w) * size_t(h);
    if (px_.size() != n * 4) {
        dirty_ = false;
        noPack_ = true;
        return;
    }
    uint32_t pal[256];
    uint16_t table[512];
    std::memset(table, 0xff, sizeof table);
    size_t np = 0;
    std::vector<uint8_t> idx(n);
    for (size_t i = 0; i < n; ++i) {
        uint32_t c;
        std::memcpy(&c, &px_[i * 4], 4);
        uint32_t slot = (c * 2654435761u) >> 23;
        while (table[slot] != 0xffff && pal[table[slot]] != c) slot = (slot + 1) & 511;
        if (table[slot] == 0xffff) {
            if (np == 256) {  // too many colours: stays raw
                dirty_ = false;
                noPack_ = true;
                return;
            }
            pal[np] = c;
            table[slot] = uint16_t(np++);
        }
        idx[i] = uint8_t(table[slot]);
    }
    const int bits = bitsFor(np);
    const size_t size = 2 + np * 4 + (n * size_t(bits) + 7) / 8;
    if (size >= px_.size()) {
        dirty_ = false;
        noPack_ = true;
        return;
    }
    std::vector<uint8_t> out(size, 0);
    out[0] = uint8_t(np & 0xff);
    out[1] = uint8_t(np >> 8);
    std::memcpy(&out[2], pal, np * 4);
    uint8_t* body = &out[2 + np * 4];
    if (bits)
        for (size_t i = 0; i < n; ++i) body[(i * bits) >> 3] |= uint8_t(idx[i] << ((i * bits) & 7));
    packed_ = std::move(out);
    ++packs;
    dirty_ = false;
    std::vector<uint8_t>().swap(px_);
}

// Raw pixels from the packed form, which stays until a write makes it stale.
void Cell::unpack() const {
    ++unpacks;
    const size_t n = size_t(w) * size_t(h);
    const size_t np = size_t(packed_[0]) | size_t(packed_[1]) << 8;
    const uint8_t* pal = &packed_[2];
    const uint8_t* body = pal + np * 4;
    const int bits = bitsFor(np);
    std::vector<uint8_t> out(n * 4);
    const unsigned mask = (1u << bits) - 1;
    for (size_t i = 0; i < n; ++i) {
        unsigned k = bits ? (body[(i * bits) >> 3] >> ((i * bits) & 7)) & mask : 0;
        std::memcpy(&out[i * 4], pal + k * 4, 4);
    }
    px_ = std::move(out);
}

void Cell::readable() const {
    if (!packed_.empty() && px_.empty()) unpack();
    markHot();
}

void Cell::writable() {
    readable();
    dirty_ = true;
    noPack_ = false;
    std::vector<uint8_t>().swap(packed_);
}

std::vector<uint8_t>& Cell::pixels() {
    if (!hot_ || !dirty_) writable();
    return px_;
}

const std::vector<uint8_t>& Cell::pixels() const {
    if (!hot_) readable();
    return px_;
}

Px Cell::at(int x, int y) const {
    if (x < 1 || x > w || y < 1 || y > h) return {};
    if (!hot_) readable();
    const uint8_t* p = &px_[(size_t(h - y) * size_t(w) + size_t(x - 1)) * 4];
    return {p[0], p[1], p[2], p[3]};
}

void Cell::set(int x, int y, Px v) {
    if (x < 1 || x > w || y < 1 || y > h) return;
    if (!hot_ || !dirty_) writable();
    uint8_t* p = &px_[(size_t(h - y) * size_t(w) + size_t(x - 1)) * 4];
    p[0] = v.r;
    p[1] = v.g;
    p[2] = v.b;
    p[3] = v.a;
}

State* Data::find(const std::string& name, int moving) {
    for (State& s : states)
        if (s.name == name && (moving < 0 || s.movement == (moving != 0))) return &s;
    return nullptr;
}

int Data::dirIndex(int dirs, int d) {
    // N=1 S=2 E=4 W=8. The sheet order is S N E W, then SE SW NE NW; a 4-direction state reads a diagonal as its
    // horizontal half.
    if (dirs == 4) {
        switch (d) {
            case 1: return 1;
            case 4:
            case 5:
            case 6: return 2;
            case 8:
            case 9:
            case 10: return 3;
            default: return 0;
        }
    }
    if (dirs == 8) {
        switch (d) {
            case 1: return 1;
            case 4: return 2;
            case 8: return 3;
            case 6: return 4;
            case 10: return 5;
            case 5: return 6;
            case 9: return 7;
            default: return 0;
        }
    }
    return 0;
}

int Data::byondDir(int dirs, int index) {
    static const int ring[8] = {2, 1, 4, 8, 6, 10, 5, 9};
    return dirs <= 1 || index < 0 || index >= 8 ? 2 : ring[index];
}

bool Data::hasDir(int dirs, int d) {
    if (d == 0 || d == 2) return true;
    if (dirs == 4) return d == 1 || d == 4 || d == 8;
    return dirs == 8 && (d == 1 || d == 4 || d == 8 || d == 5 || d == 6 || d == 9 || d == 10);
}

std::vector<State::Slot> State::slots() const {
    std::vector<Slot> out(cells.size());
    for (size_t i = 0; i < cells.size(); ++i) {
        out[i].cell = cells[i];
        if (i < delays.size()) out[i].delay = delays[i];
    }
    for (size_t i = 0; i + 2 < hotspot.size(); i += 3)
        if (hotspot[i + 2] > 0 && size_t(hotspot[i + 2]) <= out.size()) {
            Slot& s = out[size_t(hotspot[i + 2]) - 1];
            s.hot = true;
            s.hotX = hotspot[i];
            s.hotY = hotspot[i + 1];
        }
    return out;
}

void State::setSlots(std::vector<Slot> s, int dirs_, int frames_) {
    dirs = dirs_;
    frames = frames_;
    cells.clear();
    delays.clear();
    hotspot.clear();
    const bool timed = std::any_of(s.begin(), s.end(), [](const Slot& x) { return x.delay != 1; });
    for (Slot& x : s) {
        cells.push_back(std::move(x.cell));
        if (timed) delays.push_back(x.delay);
        if (x.hot) hotspot.insert(hotspot.end(), {x.hotX, x.hotY, int(cells.size())});
    }
    cells.shrink_to_fit();
}

const Cell* Data::pairedCell(const Data& op, const State& self, int byondDir, int frame) {
    if (op.states.empty()) return nullptr;
    const State* os = &op.states[0];
    for (const State& s : op.states)
        if (s.name == self.name) {
            os = &s;
            break;
        }
    if (os->cells.empty()) return nullptr;
    int di = os->dirs > 1 && hasDir(os->dirs, byondDir) ? dirIndex(os->dirs, byondDir) : 0;
    int f = os->frames > 0 ? frame % os->frames : 0;
    size_t i = size_t(f) * size_t(os->dirs) + size_t(di);
    return i < os->cells.size() ? os->cells[i].get() : os->cells[0].get();
}

const Cell* Data::cell(const State& s, int byondDir, int frame) const {
    if (frame < 0 || frame >= s.frames) return nullptr;
    // A direction the state does not carry reads nothing (a diagonal is not folded into a 4-direction state here).
    if (byondDir != 0 && byondDir != 2) {
        bool diagonal = byondDir == 5 || byondDir == 6 || byondDir == 9 || byondDir == 10;
        if (s.dirs == 1 || (s.dirs == 4 && diagonal)) return nullptr;
    }
    size_t i = size_t(frame) * size_t(s.dirs) + size_t(dirIndex(s.dirs, byondDir));
    return i < s.cells.size() ? s.cells[i].get() : nullptr;
}

// ---- parsing ------------------------------------------------------------------------------------------

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// A state's name between its quotes, where a backslash stands before a quote or a backslash.
std::string unescaped(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) ++i;
        out += s[i];
    }
    return out;
}

std::string escaped(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out;
}

std::vector<double> floats(const std::string& s) {
    std::vector<double> out;
    std::stringstream ss(s);
    std::string t;
    while (std::getline(ss, t, ',')) {
        t = trim(t);
        if (t.empty()) continue;
        char* end = nullptr;
        double v = std::strtod(t.c_str(), &end);
        if (end != t.c_str()) out.push_back(v);
    }
    return out;
}

bool metadata(const std::string& text, Data& d, std::vector<std::pair<int, int>>& counts) {
    std::stringstream ss(text);
    std::string line;
    bool begin = false;
    State* cur = nullptr;
    while (std::getline(ss, line)) {
        line = trim(line);
        if (line.empty()) continue;
        if (line[0] == '#') {
            if (line.find("BEGIN DMI") != std::string::npos) begin = true;
            if (line.find("END DMI") != std::string::npos) break;
            continue;
        }
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(line.substr(0, eq)), val = trim(line.substr(eq + 1));
        if (key == "state") {
            if (val.size() >= 2 && val.front() == '"' && val.back() == '"')
                val = unescaped(val.substr(1, val.size() - 2));
            d.states.emplace_back();
            d.states.back().name = val;
            cur = &d.states.back();
            continue;
        }
        if (!cur) {
            if (key == "version")
                d.version = val;
            else if (key == "width")
                d.w = std::atoi(val.c_str());
            else if (key == "height")
                d.h = std::atoi(val.c_str());
            continue;
        }
        if (key == "dirs")
            cur->dirs = std::atoi(val.c_str());
        else if (key == "frames")
            cur->frames = std::atoi(val.c_str());
        else if (key == "delay")
            for (double v : floats(val)) cur->delays.push_back(float(std::fabs(v)));
        else if (key == "movement")
            cur->movement = val == "1";
        else if (key == "rewind")
            cur->rewind = val == "1";
        else if (key == "loop")
            cur->loop = std::atoi(val.c_str());
        else if (key == "hotspot") {
            if (std::vector<double> v = floats(val); v.size() == 3)
                for (double x : v) cur->hotspot.push_back(int(x));
        }
    }
    if (!begin) return false;
    for (State& s : d.states) {
        if (s.dirs <= 0) s.dirs = 1;
        if (s.frames <= 0) s.frames = 1;
        if (s.dirs > 8 || s.frames > 65536) return false;
        if (!s.delays.empty()) {  // the file gives one for each frame, the last standing for any missing
            const std::vector<float> given = std::move(s.delays);
            s.delays.clear();
            for (size_t i = 0; i < size_t(s.dirs) * size_t(s.frames); ++i)
                s.delays.push_back(given[std::min(i / size_t(s.dirs), given.size() - 1)]);
            if (std::all_of(s.delays.begin(), s.delays.end(), [](float v) { return v == 1; })) s.delays.clear();
        }
        counts.emplace_back(s.dirs, s.frames);
    }
    return true;
}

struct LegacyReader {
    std::span<const uint8_t> d;
    size_t o = 0;
    bool bad = false;
    bool need(size_t n) {
        if (bad || o + n > d.size()) {
            bad = true;
            return false;
        }
        return true;
    }
    uint32_t get(int n) {
        if (!need(size_t(n))) return 0;
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v |= uint32_t(d[o + size_t(i)]) << (8 * i);
        o += size_t(n);
        return v;
    }
    std::span<const uint8_t> take(size_t n) {
        if (!need(n)) return {};
        auto r = d.subspan(o, n);
        o += n;
        return r;
    }
};

constexpr int kLegacyDim = 32;
constexpr int kLegacyPixels = kLegacyDim * kLegacyDim;

std::vector<int> unpackIndices(std::span<const uint8_t> src, int bits, size_t n) {
    std::vector<int> out(n, 0);
    if (bits == 0) return out;
    for (size_t i = 0; i < n; ++i) {
        int v = 0;
        for (int k = 0; k < bits; ++k) {
            size_t bi = i * size_t(bits) + size_t(k);
            if ((bi >> 3) >= src.size()) break;
            v |= ((src[bi >> 3] >> (bi & 7)) & 1) << k;
        }
        out[i] = v;
    }
    return out;
}

bool readLegacyImage(LegacyReader& r, int bits, int ncolors, std::vector<int>& idx) {
    size_t nruns = r.get(2);
    if (r.bad || nruns > size_t(kLegacyPixels)) return false;
    if (nruns == 0) {
        auto raw = r.take((size_t(kLegacyPixels) * size_t(bits) + 7) / 8);
        if (r.bad) return false;
        idx = unpackIndices(raw, bits, size_t(kLegacyPixels));
        for (int v : idx)
            if (v >= ncolors) return false;
        return true;
    }
    auto lens = r.take(nruns);
    if (r.bad) return false;
    size_t total = 0;
    for (uint8_t l : lens) total += l;
    if (total > size_t(kLegacyPixels)) return false;
    size_t padded = (nruns + 7) / 8 * 8;
    auto cols = unpackIndices(r.take(padded * size_t(bits) / 8), bits, padded);
    if (r.bad) return false;
    idx.clear();
    for (size_t i = 0; i < nruns; ++i) {
        if (cols[i] >= ncolors) return false;
        idx.insert(idx.end(), lens[i], cols[i]);
    }
    idx.resize(size_t(kLegacyPixels), 0);  // a short cell is transparent to the end
    return true;
}

bool parseLegacy(std::span<const uint8_t> bytes, Data& d) {
    LegacyReader r{bytes};
    if (r.get(1) != 4) return false;
    r.take(3);
    r.get(1);  // the icon-level default direction count
    int ncolors = int(r.get(2));
    if (r.bad || ncolors > 256) return false;
    std::vector<Px> pal(static_cast<size_t>(ncolors));
    for (int i = 0; i < ncolors; ++i) {
        auto b = r.take(3);
        if (r.bad) return false;
        pal[size_t(i)] = {b[0], b[2], b[1], uint8_t(i == 0 ? 0 : 255)};
    }
    int bits = 0;
    for (int v = 1; v < ncolors; v += v) ++bits;
    int nstates = int(r.get(2));
    if (r.bad) return false;
    d = Data();
    d.version = "legacy 4";
    d.w = d.h = kLegacyDim;
    struct Img {
        uint32_t low = 0, high = 0;
        std::vector<int> idx;
        bool data = false;
    };
    std::vector<Img> flat;
    std::vector<std::pair<size_t, size_t>> spans;  // per state: first image, count
    for (int si = 0; si < nstates; ++si) {
        int dirs = int(r.get(2)), frames = int(r.get(2)), delay = int(r.get(2));
        r.get(1);  // flags: their meaning is unproven
        size_t nameLen = r.get(2);
        std::string name;
        if (nameLen) {
            auto nb = r.take(nameLen);
            if (r.bad) return false;
            name.assign(nb.begin(), nb.end());
            if (size_t z = name.find('\0'); z != std::string::npos) name.resize(z);
        }
        if (r.bad || dirs <= 0 || frames <= 0 || dirs > 8 || flat.size() + size_t(dirs) * size_t(frames) > 16384)
            return false;
        State st;
        st.name = name;
        st.dirs = dirs;
        st.frames = frames;
        if (delay > 1) st.delays.assign(size_t(dirs) * size_t(frames), float(delay));
        d.states.push_back(std::move(st));
        spans.emplace_back(flat.size(), size_t(dirs) * size_t(frames));
        for (int j = 0; j < dirs * frames; ++j) {
            uint32_t key = r.get(4);
            if (r.bad) return false;
            Img im;
            im.low = key & 0xffff;
            im.high = key >> 16;
            if (im.high == 0) {
                if (!readLegacyImage(r, bits, ncolors, im.idx)) return false;
                im.data = true;
            }
            flat.push_back(std::move(im));
        }
    }
    for (size_t i = 0; i < flat.size(); ++i) {
        if (flat[i].data) continue;
        const Img* src = nullptr;
        for (size_t j = 0; j < i && !src; ++j)
            if (flat[j].high == 0 && flat[j].low == flat[i].low && flat[j].data) src = &flat[j];
        if (!src || flat[i].high != 4) return false;
        std::vector<int> out(src->idx.size());
        for (int y = 0; y < kLegacyDim; ++y)
            std::copy_n(src->idx.begin() + (kLegacyDim - 1 - y) * kLegacyDim, kLegacyDim, out.begin() + y * kLegacyDim);
        flat[i].idx = std::move(out);
        flat[i].data = true;
    }
    for (size_t si = 0; si < d.states.size(); ++si) {
        State& st = d.states[si];
        for (size_t k = 0; k < spans[si].second; ++k) {
            const Img& im = flat[spans[si].first + k];
            auto c = std::make_shared<Cell>(kLegacyDim, kLegacyDim);
            for (int p = 0; p < kLegacyPixels; ++p) {
                const Px& px = pal[size_t(im.idx[size_t(p)])];
                uint8_t* o = &c->pixels()[size_t(p) * 4];
                o[0] = px.r, o[1] = px.g, o[2] = px.b, o[3] = px.a;
            }
            c->pack();
            st.cells.push_back(std::move(c));
        }
    }
    return true;
}

}  // namespace

// -1 when the file is no PNG or its text cannot be read, 0 when it has none.
static int readDescription(std::span<const uint8_t> bytes, std::string& desc) {
    std::vector<png::Chunk> cs;
    if (!png::chunks(bytes, cs)) return -1;
    for (const png::Chunk& c : cs) {
        if (c.type != "zTXt" && c.type != "tEXt") continue;
        auto nul = std::find(c.body.begin(), c.body.end(), uint8_t(0));
        if (nul == c.body.end()) continue;
        if (std::string(c.body.begin(), nul) != "Description") continue;
        if (c.type == "tEXt") {
            desc.assign(nul + 1, c.body.end());
        } else {
            if (nul + 2 > c.body.end()) return -1;
            std::vector<uint8_t> out;
            if (!png::zlibInflate(std::span<const uint8_t>(&*(nul + 2), size_t(c.body.end() - (nul + 2))), out,
                                  16u << 20))
                return -1;
            desc.assign(out.begin(), out.end());
        }
        return 1;
    }
    return 0;
}

bool description(std::span<const uint8_t> bytes, std::string& out) { return readDescription(bytes, out) > 0; }

bool parse(std::span<const uint8_t> bytes, Data& d) {
    d = Data();
    if (decodeJpeg && bytes.size() >= 2 && bytes[0] == 0xff && bytes[1] == 0xd8) {
        CellPtr cell = decodeJpeg(bytes);
        if (!cell) return false;
        d.w = cell->w;
        d.h = cell->h;
        d.unsized = true;  // Pixel reads work even though Width() and Height() report zero.
        cell->pack();
        d.states.emplace_back();
        d.states[0].cells.push_back(std::move(cell));
        return true;
    }
    if (bytes.size() >= 4 && bytes[0] >= 2 && bytes[0] <= 4 && bytes[1] == 'D' && bytes[2] == 'M' && bytes[3] == 'I')
        return parseLegacy(bytes, d);
    if (bytes.size() >= 6 && (!std::memcmp(bytes.data(), "GIF87a", 6) || !std::memcmp(bytes.data(), "GIF89a", 6)))
        return parseGif(bytes, d);
    std::string desc;
    const int found = readDescription(bytes, desc);
    if (found < 0) return false;
    const bool haveDesc = found > 0;
    png::Image im;
    if (!png::decode(bytes, im)) return false;
    std::vector<std::pair<int, int>> counts;
    if (!haveDesc || !metadata(desc, d, counts)) {
        // A bare image is one unnamed cell.
        d = Data();
        d.version = "png";
        d.w = int(im.w);
        d.h = int(im.h);
        d.states.emplace_back();
        auto c = std::make_shared<Cell>(d.w, d.h);
        c->pixels() = im.rgba;
        c->pack();
        d.states[0].cells.push_back(std::move(c));
        return true;
    }
    if (d.w == 0) d.w = 32;
    if (d.h == 0) d.h = 32;
    if (d.w < 0 || d.h < 0 || d.w > 8192 || d.h > 8192) return false;
    size_t cols = im.w / size_t(d.w);
    if (cols == 0) return false;
    size_t idx = 0;
    for (State& s : d.states) {
        size_t n = size_t(s.dirs) * size_t(s.frames);
        for (size_t k = 0; k < n; ++k, ++idx) {
            size_t col = idx % cols, row = idx / cols;
            auto c = std::make_shared<Cell>(d.w, d.h);
            if ((row + 1) * size_t(d.h) <= im.h)
                for (int y = 0; y < d.h; ++y)
                    std::memcpy(&c->pixels()[size_t(y) * size_t(d.w) * 4],
                                &im.rgba[((row * size_t(d.h) + size_t(y)) * im.w + col * size_t(d.w)) * 4],
                                size_t(d.w) * 4);
            c->pack();
            s.cells.push_back(std::move(c));
        }
    }
    return true;
}

std::vector<uint8_t> writeDmi(const Data& d) {
    std::string meta =
        "# BEGIN DMI\nversion = 4.0\n\twidth = " + std::to_string(d.w) + "\n\theight = " + std::to_string(d.h) + "\n";
    size_t total = 0;
    for (const State& s : d.states) {
        meta += "state = \"" + escaped(s.name) + "\"\n\tdirs = " + std::to_string(s.dirs) +
                "\n\tframes = " + std::to_string(s.frames) + "\n";
        if (s.frames > 1) {
            for (int f = 0; f < s.frames; ++f) {
                const size_t i = size_t(f) * size_t(s.dirs);
                char v[24];
                std::snprintf(v, sizeof v, "%g", i < s.delays.size() ? double(s.delays[i]) : 1.0);
                meta += (f ? "," : "\tdelay = ") + std::string(v);
            }
            meta += "\n";
        }
        if (s.loop) meta += "\tloop = " + std::to_string(s.loop) + "\n";
        if (s.rewind) meta += "\trewind = 1\n";
        if (s.movement) meta += "\tmovement = 1\n";
        for (size_t i = 0; i + 2 < s.hotspot.size(); i += 3)
            meta += "\thotspot = " + std::to_string(s.hotspot[i]) + "," + std::to_string(s.hotspot[i + 1]) + "," +
                    std::to_string(s.hotspot[i + 2]) + "\n";
        total += s.cells.size();
    }
    meta += "# END DMI\n";
    int cols = std::max(1, int(std::ceil(std::sqrt(double(std::max<size_t>(total, 1))))));
    int rows = int((std::max<size_t>(total, 1) + size_t(cols) - 1) / size_t(cols));
    png::Image im;
    im.w = uint32_t(cols * std::max(1, d.w));
    im.h = uint32_t(rows * std::max(1, d.h));
    im.rgba.assign(size_t(im.w) * im.h * 4, 0);
    size_t idx = 0;
    for (const State& s : d.states)
        for (const CellPtr& c : s.cells) {
            size_t col = idx % size_t(cols), row = idx / size_t(cols);
            ++idx;
            for (int y = 0; y < std::min(c->h, d.h); ++y)
                std::memcpy(&im.rgba[((row * size_t(d.h) + size_t(y)) * im.w + col * size_t(d.w)) * 4],
                            &std::as_const(*c).pixels()[size_t(y) * size_t(c->w) * 4], size_t(std::min(c->w, d.w)) * 4);
        }
    return png::encode(im, meta);
}

// ---- colour parsing -----------------------------------------------------------------------------------

bool parseColor(const std::string& s, Px& out, bool& hasAlpha) {
    hasAlpha = false;
    if (s.empty() || s[0] != '#') {
        static const struct {
            const char* n;
            uint8_t r, g, b;
        } named[] = {{"black", 0, 0, 0},         {"silver", 0xC0, 0xC0, 0xC0}, {"gray", 0x80, 0x80, 0x80},
                     {"grey", 0x80, 0x80, 0x80}, {"white", 255, 255, 255},     {"maroon", 0x80, 0, 0},
                     {"red", 255, 0, 0},         {"purple", 0x80, 0, 0x80},    {"fuchsia", 255, 0, 255},
                     {"magenta", 255, 0, 255},   {"green", 0, 0xC0, 0},        {"lime", 0, 255, 0},
                     {"olive", 0x80, 0x80, 0},   {"gold", 0x80, 0x80, 0},      {"yellow", 255, 255, 0},
                     {"navy", 0, 0, 0x80},       {"blue", 0, 0, 255},          {"teal", 0, 0x80, 0x80},
                     {"aqua", 0, 255, 255},      {"cyan", 0, 255, 255}};
        std::string l = s;
        for (char& c : l) c = char(std::tolower(static_cast<unsigned char>(c)));
        for (const auto& n : named)
            if (l == n.n) {
                out = {n.r, n.g, n.b, 255};
                return true;
            }
        return false;
    }
    int d[8], n = 0;
    for (size_t i = 1; i < s.size(); ++i) {
        char c = s[i];
        int v = c >= '0' && c <= '9'   ? c - '0'
                : c >= 'a' && c <= 'f' ? c - 'a' + 10
                : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                       : -1;
        if (v < 0 || n == 8) return false;
        d[n++] = v;
    }
    switch (n) {
        case 3: out = {uint8_t(d[0] * 17), uint8_t(d[1] * 17), uint8_t(d[2] * 17), 255}; return true;
        case 4:
            out = {uint8_t(d[0] * 17), uint8_t(d[1] * 17), uint8_t(d[2] * 17), uint8_t(d[3] * 17)};
            hasAlpha = true;
            return true;
        case 6:
            out = {uint8_t(d[0] << 4 | d[1]), uint8_t(d[2] << 4 | d[3]), uint8_t(d[4] << 4 | d[5]), 255};
            return true;
        case 8:
            out = {uint8_t(d[0] << 4 | d[1]), uint8_t(d[2] << 4 | d[3]), uint8_t(d[4] << 4 | d[5]),
                   uint8_t(d[6] << 4 | d[7])};
            hasAlpha = true;
            return true;
    }
    return false;
}

// ---- blending -----------------------------------------------------------------------------------------

namespace {

uint8_t clamp8(double v) {
    if (!(v > 0)) return 0;
    if (v >= 255) return 255;
    return uint8_t(v + 0.5);
}
uint8_t round8(double v) {
    if (v <= 0) return 0;
    if (v >= 255) return 255;
    return uint8_t(std::round(v));
}

Px overComposite(Px bottom, Px top) {
    if (bottom.a == 0) return top;
    double sa = top.a / 255.0, da = bottom.a / 255.0, oa = sa + da * (1 - sa);
    auto ch = [&](uint8_t t, uint8_t b) { return clamp8(double(round8(t * sa)) + b * (1 - sa)); };
    return {ch(top.r, bottom.r), ch(top.g, bottom.g), ch(top.b, bottom.b), clamp8(oa * 255)};
}

template <class Op>
Px channelBlend(Px s, Px o, Op op) {
    double sa = s.a / 255.0, da = o.a / 255.0;
    return {clamp8(op(s.r, o.r)), clamp8(op(s.g, o.g)), clamp8(op(s.b, o.b)), clamp8(255 * sa * da)};
}

}  // namespace

Px blendPixel(Blend mode, Px self, Px other) {
    if (self.a == 0) self.r = self.g = self.b = 0;
    if (other.a == 0) other.r = other.g = other.b = 0;
    switch (mode) {
        case kOverlay: return overComposite(self, other);
        case kUnderlay: return overComposite(other, self);
        case kOr: {
            double sa = self.a / 255.0, da = other.a / 255.0, oa = sa + da * (1 - sa);
            return {clamp8(double(self.r) + other.r), clamp8(double(self.g) + other.g),
                    clamp8(double(self.b) + other.b), clamp8(oa * 255)};
        }
        case kAdd:
        case kAnd: return channelBlend(self, other, [](double a, double b) { return a + b; });
        case kSubtract: return channelBlend(self, other, [](double a, double b) { return a - b; });
        case kMultiply: return channelBlend(self, other, [](double a, double b) { return a * b / 255; });
    }
    return self;
}

void blendWith(Cell& dst, Blend mode, const Cell& src, int offX, int offY) {
    for (int y = 1; y <= dst.h; ++y)
        for (int x = 1; x <= dst.w; ++x) {
            int sx = x - offX, sy = y - offY;
            if (sx < 1 || sx > src.w || sy < 1 || sy > src.h) continue;
            dst.set(x, y, blendPixel(mode, dst.at(x, y), src.at(sx, sy)));
        }
}

void blendColor(Cell& dst, Blend mode, Px col) {
    for (int y = 1; y <= dst.h; ++y)
        for (int x = 1; x <= dst.w; ++x) dst.set(x, y, blendPixel(mode, dst.at(x, y), col));
}

void scaleRgb(Cell& c, double f) {
    if (f < 0) return;
    auto sc = [&](uint8_t v) { return clamp8(std::round(double(v) * f)); };
    for (int y = 1; y <= c.h; ++y)
        for (int x = 1; x <= c.w; ++x) {
            Px p = c.at(x, y);
            c.set(x, y, {sc(p.r), sc(p.g), sc(p.b), p.a});
        }
}

// ---- geometry -----------------------------------------------------------------------------------------

void drawBox(Cell& c, Px col, int x1, int y1, int x2, int y2) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    x1 = std::max(x1, 1);
    y1 = std::max(y1, 1);
    x2 = std::min(x2, c.w);
    y2 = std::min(y2, c.h);
    for (int y = y1; y <= y2; ++y)
        for (int x = x1; x <= x2; ++x) c.set(x, y, col);
}

Cell scaled(const Cell& c, int w, int h) {
    if (int64_t(w) * h > kMaxPixels) w = h = 1;
    w = std::max(w, 1);
    h = std::max(h, 1);
    Cell dst(w, h);
    // Along an axis that shrinks a result pixel averages the source pixels it covers, by the length covered; along one
    // that grows it is the pixel its start falls in. Clear pixels count for the alpha only.
    struct Part {
        int at;
        int64_t len;
    };
    auto axis = [](int dstN, int srcN) {
        std::vector<std::vector<Part>> out(static_cast<size_t>(dstN));
        for (int64_t d = 0; d < dstN; ++d) {  // a source pixel is dstN long and a result pixel srcN
            const int64_t from = d * srcN, to = from + srcN;
            if (dstN >= srcN) {
                out[size_t(d)].push_back({int(from / dstN), srcN});
                continue;
            }
            for (int64_t i = from / dstN; i * dstN < to; ++i)
                out[size_t(d)].push_back({int(i), std::min(to, (i + 1) * dstN) - std::max(from, i * dstN)});
        }
        return out;
    };
    const std::vector<std::vector<Part>> xs = axis(w, c.w), ys = axis(h, c.h);
    const int64_t area = int64_t(c.w) * c.h;
    for (size_t dy = 0; dy < size_t(h); ++dy)
        for (size_t dx = 0; dx < size_t(w); ++dx) {
            int64_t sum[4] = {}, seen = 0;
            for (const Part& y : ys[dy])
                for (const Part& x : xs[dx]) {
                    const uint8_t* p = &c.pixels()[(size_t(y.at) * size_t(c.w) + size_t(x.at)) * 4];
                    if (!p[3]) continue;
                    const int64_t part = x.len * y.len;
                    seen += part;
                    for (int k = 0; k < 4; ++k) sum[k] += p[k] * part;
                }
            if (!seen) continue;
            uint8_t* o = &dst.pixels()[(dy * size_t(w) + dx) * 4];
            for (int k = 0; k < 3; ++k) o[k] = uint8_t(sum[k] / seen);
            o[3] = uint8_t(sum[3] / area);
        }
    return dst;
}

Cell cropped(const Cell& c, int x1, int y1, int x2, int y2) {
    if (x1 > x2) std::swap(x1, x2);
    if (y1 > y2) std::swap(y1, y2);
    int64_t w64 = std::max<int64_t>(int64_t(x2) - x1 + 1, 1), h64 = std::max<int64_t>(int64_t(y2) - y1 + 1, 1);
    if (w64 * h64 > kMaxPixels) w64 = h64 = 1;
    int w = int(w64), h = int(h64);
    Cell dst(w, h);
    for (int y = 1; y <= h; ++y)
        for (int x = 1; x <= w; ++x) dst.set(x, y, c.at(x1 + x - 1, y1 + y - 1));
    return dst;
}

// Only a square cell turns. A right angle moves the pixels; at any other each pixel goes to the up to four around the
// place it turns to, and each of those keeps the one that covers it most.
Cell turned(const Cell& c, double angle) {
    const float deg = float(angle);
    const int n = c.w;
    if (c.w != c.h || !(std::fabs(deg) < 1e9f)) return c;
    const int whole = int(deg);
    const bool right = float(whole) == deg && whole % 90 == 0;
    if (right && whole % 360 == 0) return c;
    Cell dst(n, n);
    // Places count from 0 at the top left.
    auto from = [&](int x, int y) { return c.at(x + 1, n - y); };
    auto to = [&](int x, int y, Px p) { dst.set(x + 1, n - y, p); };
    if (right) {
        const int quarter = (whole / 90 % 4 + 4) % 4;
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                if (quarter == 1)
                    to(n - 1 - y, x, from(x, y));
                else if (quarter == 3)
                    to(y, n - 1 - x, from(x, y));
                else
                    to(n - 1 - x, n - 1 - y, from(x, y));
            }
        return dst;
    }
    const float rad = deg * 0.01745328f, s = std::sin(rad), co = std::cos(rad), mid = float(n - 1) * 0.5f;
    std::vector<float> best(size_t(n) * size_t(n), 0.0f);
    for (int y = 0; y < n; ++y) {
        const float dy = float(y) - mid, dyc = dy * co, dys = dy * s;
        for (int x = 0; x < n; ++x) {
            const float dx = float(x) - mid;
            const long double exact = static_cast<long double>(dx) * co + mid - dys;
            const float fx = float(exact), fy = float(static_cast<long double>(dx) * s + mid + dyc);
            const int xs[2] = {int(std::floor(double(exact + 0.1))), int(std::ceil(double(exact) - 0.1))};
            const int ys[2] = {int(std::floor(double(fy) + 0.1)), int(std::ceil(double(fy) - 0.1))};
            const float wx[2] = {float(double(xs[0]) - fx + 1), float(1 - (double(xs[1]) - fx))};
            const float wy[2] = {float(double(ys[0]) - fy + 1), float(1 - (double(ys[1]) - fy))};
            for (int i = 0; i < 2; ++i)
                for (int j = 0; j < 2; ++j) {
                    if (xs[i] < 0 || xs[i] >= n || ys[j] < 0 || ys[j] >= n) continue;
                    float& b = best[size_t(ys[j]) * size_t(n) + size_t(xs[i])];
                    const double covers = double(wx[i]) * wy[j];
                    if (double(b) > covers) continue;
                    b = float(covers);
                    to(xs[i], ys[j], from(x, y));
                }
        }
    }
    return dst;
}

Cell flipped(const Cell& c, int dir) {
    if (c.w != c.h && (dir & 3) && (dir & 12)) return c;  // a diagonal needs a square
    Cell dst(c.w, c.h);
    bool vertical = dir & (1 | 2), horizontal = dir & (4 | 8);
    bool opposed = ((dir & 1) && (dir & 2)) || ((dir & 4) && (dir & 8));
    bool diagonal = vertical && horizontal && !opposed && c.w == c.h;
    bool anti = diagonal && (dir == 5 || dir == 10);
    bool mainD = diagonal && !anti;
    for (int y = 1; y <= c.h; ++y)
        for (int x = 1; x <= c.w; ++x) {
            int sx = x, sy = y;
            if (anti) {
                sx = c.h + 1 - y;
                sy = c.w + 1 - x;
            } else if (mainD) {
                sx = y;
                sy = x;
            } else if (opposed) {
            } else {
                if (horizontal) sx = c.w + 1 - x;
                if (vertical) sy = c.h + 1 - y;
            }
            dst.set(x, y, c.at(sx, sy));
        }
    return dst;
}

Cell shifted(const Cell& c, int dir, int offset, bool wrap) {
    int dx = 0, dy = 0;
    if (dir & 1)
        dy = offset;
    else if (dir & 2)
        dy = -offset;
    if (dir & 4)
        dx = offset;
    else if (dir & 8)
        dx = -offset;
    Cell dst(c.w, c.h);
    auto mod = [](int64_t v, int64_t n) {
        v %= n;
        return v < 0 ? v + n : v;
    };
    for (int y = 1; y <= c.h; ++y)
        for (int x = 1; x <= c.w; ++x) {
            int64_t sx = int64_t(x) - dx, sy = int64_t(y) - dy;
            if (wrap) {
                sx = mod(sx - 1, c.w) + 1;
                sy = mod(sy - 1, c.h) + 1;
            }
            if (sx < INT32_MIN / 2 || sx > INT32_MAX / 2 || sy < INT32_MIN / 2 || sy > INT32_MAX / 2) continue;
            dst.set(x, y, c.at(int(sx), int(sy)));
        }
    return dst;
}

void swapColor(Cell& c, Px old, Px nw, bool exact) {
    for (int y = 1; y <= c.h; ++y)
        for (int x = 1; x <= c.w; ++x) {
            Px p = c.at(x, y);
            const bool same = p.r == old.r && p.g == old.g && p.b == old.b;
            if (exact ? p.a != old.a || (p.a && !same) : !p.a || !same) continue;
            c.set(x, y, exact || !nw.a ? nw : Px{nw.r, nw.g, nw.b, p.a});
        }
}

namespace {
uint8_t clampF(float v) {
    if (v <= 0) return 0;
    if (v >= 254.5f) return 255;
    return uint8_t(v + 0.5f);
}
}  // namespace

void mapColors(Cell& c, const float* m) {
    for (int y = 1; y <= c.h; ++y)
        for (int x = 1; x <= c.w; ++x) {
            Px p = c.at(x, y);
            float r = p.r, g = p.g, b = p.b, a = p.a;
            c.set(x, y,
                  {clampF(r * m[0] + g * m[4] + b * m[8] + a * m[12] + 255 * m[16]),
                   clampF(r * m[1] + g * m[5] + b * m[9] + a * m[13] + 255 * m[17]),
                   clampF(r * m[2] + g * m[6] + b * m[10] + a * m[14] + 255 * m[18]),
                   clampF(r * m[3] + g * m[7] + b * m[11] + a * m[15] + 255 * m[19])});
        }
}

void setIntensity(Cell& c, float r, float g, float b) {
    for (int y = 1; y <= c.h; ++y)
        for (int x = 1; x <= c.w; ++x) {
            Px p = c.at(x, y);
            c.set(x, y, {clampF(float(p.r) * r), clampF(float(p.g) * g), clampF(float(p.b) * b), p.a});
        }
}

}  // namespace within::vm::icon
