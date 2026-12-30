// /icon: construction from a .dmi resource or another icon, and the member procs that read and edit its pixels. The
// pixel rules are in icon.cpp; this file is the DM argument layer.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "host.h"
#include "icon.h"
#include "opcodes.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

namespace {

using icon::Data;

// Cells an operation unpacked stay raw for the next one; past a thousand of them they are packed.
struct PackOnExit {
    ~PackOnExit() { icon::Cell::packExcess(); }
};

bool isIconDatum(Interp& in, const Value& v) {
    if (!v.isHeap() || v.isString() || v.isList() || v.tag() == Tag::DatumType) return false;
    if (in.iconTypeId == -2) in.iconTypeId = in.prog.typeByPath("/icon");
    int t = in.typeOf(v);
    return t >= 0 && t == in.iconTypeId;
}

// The parsed file behind a resource record, shared and never edited.
std::shared_ptr<const Data> fileOf(Interp& in, const dmb::RscResource& r) {
    auto it = in.iconFiles.find(uint32_t(r.ordinal));
    if (it != in.iconFiles.end()) return it->second;
    auto d = std::make_shared<Data>();
    std::shared_ptr<const Data> out;
    if (in.prog.rsc && icon::parse(in.prog.rsc->bytes(r), *d)) out = std::move(d);
    if (in.prog.rsc) in.prog.rsc->dropResident(r);  // the pixels are decoded now; the file pages are not needed
    // Decoded sheets are kept for the next construction; past 192 MiB the cache starts over (icons already built
    // from a file keep their cells through the shared pointers).
    constexpr size_t kCacheCap = size_t(192) << 20;
    if (out) {
        size_t bytes = 0;
        for (const icon::State& s : out->states)
            for (const icon::CellPtr& c : s.cells) bytes += size_t(c->w) * size_t(c->h) * 4;
        if (in.iconFilesBytes + bytes > kCacheCap) {
            in.iconFiles.clear();
            in.iconFilesBytes = 0;
        }
        in.iconFilesBytes += bytes;
    }
    in.iconFiles.emplace(uint32_t(r.ordinal), out);
    return out;
}

uint32_t contentId(const std::vector<uint8_t>& d) {
    uint32_t crc = 0xFFFFFFFFu;
    for (uint8_t b : d) {
        crc ^= uint32_t(b) << 24;
        for (int k = 0; k < 8; ++k) crc = (crc & 0x80000000u) ? (crc << 1) ^ 0xAFu : crc << 1;
    }
    return crc;
}

// An independent, editable icon from anything icon-shaped: an /icon, a resource or a file name.
std::shared_ptr<Data> copyOf(Interp& in, const Value& v) {
    if (isIconDatum(in, v)) {
        auto it = in.iconData.find(v.datum());
        return it == in.iconData.end() ? std::make_shared<Data>() : std::make_shared<Data>(*it->second);
    }
    if (in.prog.isResource(v) && v.immediateId() >= Program::kIconCacheBase) {
        auto it = in.iconCache.find(v.immediateId());
        auto d = it == in.iconCache.end() ? std::make_shared<Data>() : std::make_shared<Data>(*it->second);
        if (!d->states.empty()) d->unsized = false;
        return d;
    }
    if (in.isFileValue(v)) {
        // file(): the resource cache is by content, so a file whose bytes are a compiled resource is that resource
        // (its recipe names the compiled ordinal); any other file takes a place of its own in the table.
        std::vector<uint8_t> bytes;
        if (!fileBytesOf(in, v, bytes) || bytes.empty()) return nullptr;
        Value cv = in.prog.resourceValue(contentId(bytes));
        if (in.prog.resourceOf(cv)) return copyOf(in, cv);
        auto d = std::make_shared<Data>();
        if (!icon::parse(bytes, *d)) return nullptr;
        d->file = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
        d->fileName = std::filesystem::absolute(in.toText(v)).lexically_normal().string();
        uint32_t ord = in.host ? in.host->fileOrdinal(v) : 0xffffffffu;
        if (ord < 0xffff) {
            d->prog = {0x01, uint8_t(ord), uint8_t(ord >> 8), uint8_t(ord >> 16), uint8_t(ord >> 24), 0x08};
            d->progOk = true;
        }
        return d;
    }
    Value rv = v;
    const dmb::RscResource* r = in.prog.resourceOf(v);
    if (!r && v.isString()) {
        rv = in.prog.resourceByName(v.str()->view());
        r = in.prog.resourceOf(rv);
    }
    if (!r) {
        // A file written at run time (fcopy, rust_g): its pixels are read now, so the icon outlives the file.
        if (!v.isString() || v.str()->len() == 0 || v.str()->view()[0] == '#') return nullptr;
        std::string_view n = v.str()->view();
        if (n.find('.') == std::string_view::npos) return nullptr;
        std::ifstream is{std::string(n), std::ios::binary};
        if (!is) return nullptr;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());
        auto d = std::make_shared<Data>();
        if (!icon::parse(bytes, *d)) return nullptr;
        d->file = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
        return d;
    }
    std::shared_ptr<const Data> f = fileOf(in, *r);
    if (!f) return nullptr;
    auto d = std::make_shared<Data>(*f);
    uint32_t ord = rv.immediateId();  // the wire ordinal of the file: a recipe names it
    if (ord < 0xffff) {
        d->prog = {0x01, uint8_t(ord), uint8_t(ord >> 8), uint8_t(ord >> 16), uint8_t(ord >> 24), 0x08};
        d->progOk = true;
    }
    return d;
}

int intArg(const std::vector<Value>& a, size_t i, int def) {
    if (i >= a.size() || a[i].isNull()) return def;
    return toI32(numOf(a[i]));
}
bool has(const std::vector<Value>& a, size_t i) { return i < a.size() && !a[i].isNull(); }

// A moving argument as Data::find takes it: null is either kind of state.
int movingArg(const std::vector<Value>& a, size_t i) { return has(a, i) ? (intArg(a, i, 0) != 0 ? 1 : 0) : -1; }

struct ColorArg {
    bool ok = false, isNull = false, hasAlpha = false;
    icon::Px c;
};
ColorArg colorArg(const Value& v) {
    ColorArg r;
    if (v.isNull()) {
        r.ok = r.isNull = true;
        return r;
    }
    if (!v.isString()) return r;
    r.ok = icon::parseColor(std::string(v.str()->view()), r.c, r.hasAlpha);
    return r;
}

int wireDir(int dir) {  // DM direction -> S N E W SE SW NE NW
    switch (dir) {
        case 2: return 0;
        case 1: return 1;
        case 4: return 2;
        case 8: return 3;
        case 6: return 4;
        case 10: return 5;
        case 5: return 6;
        case 9: return 7;
    }
    return -1;
}

int wireBlend(icon::Blend m) {
    static const int t[7] = {0, 1, 4, 7, 3, 2, 8};
    return t[int(m)];
}

constexpr size_t kMaxSteps = 256;

struct Step {
    Data& d;
    std::vector<uint8_t> b;
    size_t more = 0;  // the length of what has no recorded shape
    bool ok = true;
    explicit Step(Data& d_) : d(d_) { d.file.reset(); }
    Step& u8(int v) {
        b.push_back(uint8_t(v));
        return *this;
    }
    Step& i16(int64_t v) {
        if (v < -32768 || v > 32767) ok = false;
        b.push_back(uint8_t(v));
        b.push_back(uint8_t(v >> 8));
        return *this;
    }
    Step& f32(float v) {
        uint8_t raw[4];
        std::memcpy(raw, &v, 4);
        b.insert(b.end(), raw, raw + 4);
        return *this;
    }
    Step& i32(int32_t v) {
        for (int k = 0; k < 4; ++k) b.push_back(uint8_t(uint32_t(v) >> (8 * k)));
        return *this;
    }
    Step& colour(icon::Px c) { return u8(0x03).u8(c.r).u8(c.g).u8(c.b).u8(c.a); }
    Step& str(const std::string& s) {
        b.push_back(0x05);
        b.insert(b.end(), s.begin(), s.end());
        b.push_back(0);
        return *this;
    }
    Step& operand(const Data& o) {
        if (!o.progOk) {
            ok = false;
            more += o.steps;
        }
        b.insert(b.end(), o.prog.begin(), o.prog.end());
        return *this;
    }
    Step& fail() {
        ok = false;
        return *this;
    }
    void done() {
        d.steps += b.size() + more;
        if (d.steps > kMaxSteps) d.unsized = false;  // it is pixels from here on, and those have a size
        if (!d.progOk) return;
        if (ok && d.prog.size() + b.size() <= kMaxSteps) {
            d.prog.insert(d.prog.end(), b.begin(), b.end());
        } else {
            d.progOk = false;
            d.prog.clear();
        }
    }
};

Value pixelString(Interp& in, icon::Px p) {
    if (p.a == 0) return Value();
    char b[16];
    if (p.a == 255)
        std::snprintf(b, sizeof b, "#%02x%02x%02x", p.r, p.g, p.b);
    else
        std::snprintf(b, sizeof b, "#%02x%02x%02x%02x", p.r, p.g, p.b, p.a);
    return in.str(b);
}

// The cell Blend and Insert read from an icon operand: its first state, south, first frame.
const icon::Cell* firstCell(const Data& d) {
    if (d.states.empty()) return nullptr;
    return d.cell(d.states[0], 2, 0);
}

// Blends each cell of `d` with the cell of `op` that pairs with it. A state that has fewer directions or frames than
// the operand's matching state grows to the operand's counts first, each new cell starting as the receiver's cell for
// that direction and frame.
void blendPaired(Data& d, const Data& op, icon::Blend mode, int offX, int offY) {
    for (icon::State& s : d.states) {
        const icon::State* os = op.states.empty() ? nullptr : &op.states[0];
        for (const icon::State& c : op.states)
            if (c.name == s.name) {
                os = &c;
                break;
            }
        if (os && !os->cells.empty() && !s.cells.empty() && (os->dirs > s.dirs || os->frames > s.frames)) {
            const int nd = std::max(s.dirs, os->dirs), nf = std::max(s.frames, os->frames);
            const std::vector<icon::State::Slot> old = s.slots();
            std::vector<icon::State::Slot> grown;
            for (int fr = 0; fr < nf; ++fr)
                for (int di = 0; di < nd; ++di) {
                    int bd = Data::byondDir(nd, di);
                    int sdi = s.dirs > 1 && Data::hasDir(s.dirs, bd) ? Data::dirIndex(s.dirs, bd) : 0;
                    size_t at = size_t(fr % s.frames) * size_t(s.dirs) + size_t(sdi);
                    grown.push_back(old[std::min(at, old.size() - 1)]);
                }
            if (s.frames == 1 && nf > 1) s.rewind = os->rewind;
            s.setSlots(std::move(grown), nd, nf);
        }
        for (size_t i = 0; i < s.cells.size(); ++i) {
            int dir = Data::byondDir(s.dirs, int(i % size_t(std::max(s.dirs, 1))));
            int frame = int(i / size_t(std::max(s.dirs, 1)));
            const icon::Cell* oc = Data::pairedCell(op, s, dir, frame);
            if (!oc) continue;
            icon::Cell snap = *oc;
            if (s.cells[i].use_count() > 1) s.cells[i] = std::make_shared<icon::Cell>(*s.cells[i]);
            icon::blendWith(*s.cells[i], mode, snap, offX, offY);
        }
    }
}

// DM names a member's arguments; a call that names them arrives with the names in an association.
std::vector<Value> bindNames(Interp& in, std::vector<Value> args, std::initializer_list<const char*> names) {
    const Value& sp = in.methodSpread;
    if (!sp.isList() || !sp.list()->hasAssoc()) return args;
    const List* l = sp.list();
    std::vector<Value> out(names.size());
    size_t next = 0;
    for (const Value& e : *l) {
        if (e.isString() && l->assocHas(e)) {
            size_t k = 0;
            for (const char* n : names) {
                if (e.str()->view() == n) {
                    out[k] = l->assocGet(e);
                    break;
                }
                ++k;
            }
            continue;
        }
        if (next < out.size()) out[next++] = e;
    }
    return out;
}

// Expands MapColors' argument shapes into the 20-slot layout.
bool mapColorsMatrix(const std::vector<Value>& a, float (&m)[20]) {
    std::fill(m, m + 20, 0.0f);
    if (a.empty()) return false;
    if (a[0].isString() || a[0].isNull()) {
        // Three or four colours are the rgb rows and a constant, their alpha digits unread; five are the rgba rows and
        // the constant, each of which must carry its alpha.
        if (a.size() < 3 || a.size() > 5) return false;
        for (size_t i = 0; i < a.size(); ++i) {
            if (a[i].isNull()) return false;
            ColorArg c = colorArg(a[i]);
            if (!c.ok || (a.size() == 5 && !c.hasAlpha)) return false;
            const size_t row = a.size() < 5 && i == 3 ? 4 : i;
            m[row * 4 + 0] = c.c.r / 255.0f;
            m[row * 4 + 1] = c.c.g / 255.0f;
            m[row * 4 + 2] = c.c.b / 255.0f;
            if (a.size() == 5) m[row * 4 + 3] = c.c.a / 255.0f;
        }
        if (a.size() < 5) m[15] = 1;
        return true;
    }
    if (a.size() == 9 || a.size() == 12) {
        for (size_t i = 0; i < a.size() / 3; ++i) {
            size_t base = i < 3 ? i * 4 : 16;
            for (size_t j = 0; j < 3; ++j) m[base + j] = numOf(a[i * 3 + j]);
        }
        m[15] = 1;
        return true;
    }
    if (a.size() == 16 || a.size() == 20) {
        for (size_t i = 0; i < a.size(); ++i) m[i] = numOf(a[i]);
        return true;
    }
    return false;
}

void syncSize(Data& d) {
    for (const icon::State& s : d.states)
        if (!s.cells.empty()) {
            d.w = s.cells[0]->w;
            d.h = s.cells[0]->h;
            return;
        }
}

// Insert(new_icon, icon_state, dir, frame, moving, delay): the source's first state goes into the named one.
bool insertInto(Interp& in, Data& d, const std::vector<Value>& a, std::shared_ptr<Data>& srcOut) {
    if (a.empty() || a[0].isNull()) {  // Insert(null) leaves nothing to size or read
        d = Data();
        d.dead = true;
        return false;
    }
    std::shared_ptr<Data> src = copyOf(in, a[0]);
    if (!src || src->states.empty()) return false;
    srcOut = src;
    const std::string name = a.size() > 1 && a[1].isString() ? std::string(a[1].str()->view()) : std::string();
    const int dmDir = intArg(a, 2, 0), dmFrame = intArg(a, 3, 0);
    const int dir = dmDir ? Data::dirIndex(8, dmDir) : -1, frame = dmFrame > 0 ? dmFrame - 1 : -1;  // -1: not given
    const bool moving = intArg(a, 4, 0) != 0;  // null replaces the non-movement state
    float delay = has(a, 5) ? numOf(a[5]) : 0.0f;
    using Slot = icon::State::Slot;

    if (d.states.empty()) {
        d.w = src->w;
        d.h = src->h;
    } else if (src->w != d.w || src->h != d.h) {  // the receiver takes the size of what goes into it
        d.mapCells([&](const icon::Cell& c) { return icon::scaled(c, src->w, src->h); });
        d.w = src->w;
        d.h = src->h;
    }
    const icon::State& s = src->states[0];
    icon::State* t = d.find(name, moving);
    if (!t) {
        d.states.push_back(s);
        t = &d.states.back();
        t->name = name;
        t->movement = moving;
        if (dir >= 0 || frame >= 0) {  // blank cells, of which the source fills some; only the flags are its own
            const int nd = dir > 3 ? 8 : dir > 0 ? 4 : 1, nf = frame >= 0 && frame < 16 ? frame + 1 : 1;
            std::vector<Slot> blank(size_t(nd) * size_t(nf));
            for (Slot& c : blank) c.cell = std::make_shared<icon::Cell>(d.w, d.h);
            t->setSlots(std::move(blank), nd, nf);
        }
    }
    std::vector<Slot> old = t->slots();
    const std::vector<Slot> from = s.slots();
    const size_t od = size_t(t->dirs), of = size_t(t->frames), sd = size_t(s.dirs), sf = size_t(s.frames);
    if (old.size() < od * of || from.size() < sd * sf) return false;
    // A frame inserted without a delay takes that of the frame before it (the first, of the one after).
    if (delay == 0 && frame >= 0) {
        if (frame == 0)
            delay = of > 1 ? old[od].delay : 1.0f;
        else
            delay = old[(std::min(size_t(frame), of) - 1) * od].delay;
    }
    if (delay != 0) t->rewind = delay < 0;
    delay = std::fabs(delay);
    if (frame > t->frames + 15) return true;

    const size_t nd = dir < 0 ? std::max(od, sd) : std::max(od, size_t(dir > 3 ? 8 : dir > 0 ? 4 : 1));
    const size_t nf = std::max(of, frame < 0 ? (dir < 0 ? sf : size_t(1)) : size_t(frame) + 1);
    const size_t frames = frame < 0 && dir >= 0 ? std::max(nf, sf) : nf;
    std::vector<Slot> now(nd * frames);
    for (size_t f = 0; f < frames; ++f)
        for (size_t k = 0; k < nd; ++k) {
            Slot& c = now[f * nd + k];
            if (f < of && k < od) {
                c = old[f * od + k];
            } else {
                c.cell = std::make_shared<icon::Cell>(d.w, d.h);
                c.delay = old[f % of * od + (k < od ? k : 0)].delay;
            }
        }
    auto put = [&](size_t f, size_t k, const Slot& c) {
        Slot& to = now[f * nd + k];
        to = c;
        if (delay != 0) to.delay = delay;
    };
    if (dir >= 0) {
        const size_t k = size_t(dir) < sd ? size_t(dir) : 0;
        if (frame >= 0)
            put(size_t(frame), size_t(dir), from[(size_t(frame) < sf ? size_t(frame) : 0) * sd + k]);
        else
            for (size_t f = 0; f < frames; ++f) put(f, size_t(dir), from[f % sf * sd + k]);
    } else if (frame >= 0) {
        for (size_t k = 0; k < (sd == 1 ? nd : sd); ++k) put(size_t(frame), k, from[sd == 1 ? 0 : k]);
    } else if (sd == 1) {
        for (size_t f = 0; f < (sf == 1 ? frames : sf); ++f)
            for (size_t k = 0; k < nd; ++k) put(f, k, from[sf == 1 ? 0 : f]);
    } else {
        // One frame of several directions leaves the first frame as it was.
        for (size_t f = 0; f < (sf == 1 ? frames : sf); ++f)
            for (size_t k = 0; k < sd; ++k) put(f, k, sf > 1 ? from[f * sd + k] : f ? from[k] : Slot(now[k]));
    }
    t->setSlots(std::move(now), int(nd), int(frames));
    return true;
}

Value statesList(Interp& in, const Data* d) {
    Value l = makeList(in);
    if (!d) return l;
    for (const icon::State& s : d->states) {
        Value k = in.str(s.name);
        if (l.list()->assocHas(k)) continue;  // a name a file repeats (or has moving and not) is listed once
        l.list()->append(k);
        l.list()->assocSet(k, Value());
    }
    return l;
}

bool builtinMemberName(const std::string& n) {
    static const char* const kAll[] = {"Width",   "Height",    "IconStates", "GetPixel",     "Blend",
                                       "DrawBox", "Scale",     "Crop",       "Turn",         "Flip",
                                       "Shift",   "SwapColor", "MapColors",  "SetIntensity", "Insert"};
    for (const char* m : kAll)
        if (n == m) return true;
    return false;
}

}  // namespace

// A world that mixes call arities gets a compiled `/icon/proc/Blend` stub; it only marshals arguments into the
// native, which is what the member call runs instead.
bool isIconBuiltinStub(Interp& in, const Value& recv, const ProcInfo* p) {
    if (!p || p->path.rfind("/icon/proc/", 0) != 0 || !isIconDatum(in, recv)) return false;
    return builtinMemberName(p->path.substr(11));
}

// ---- construction ------------------------------------------------------------------------------------------

// Whether an icon source is read from disk: a file(), or a text that is neither a compiled resource nor an icon_state
// spelling. The security level is asked before the file is read.
bool iconRefused(Interp& in, Frame& f, const Value& recv, const char* member, const std::vector<Value>& args,
                 const std::vector<Value>& defaults, const Value& v, bool plainText, Status& st) {
    if (in.isFileValue(v)) return in.diskRefusedNative(f, recv, member, args, defaults, in.filePath(v), st);
    if (plainText && v.isString() && v.str()->len() && v.str()->view()[0] != '#' && !in.prog.resourceOf(v) &&
        !in.prog.resourceOf(in.prog.resourceByName(v.str()->view())) &&
        v.str()->view().find('.') != std::string_view::npos)
        return in.diskRefusedNative(f, recv, member, args, defaults, std::string(v.str()->view()), st);
    return false;
}

Status iconConstruct(Interp& in, Frame& f, const Value& obj, const std::vector<Value>& posIn,
                     const std::vector<std::pair<std::string, Value>>& named) {
    PackOnExit packGuard;
    obj.datum()->noteChanged();
    std::vector<Value> pos = posIn;
    static const char* const kNames[5] = {"icon", "icon_state", "dir", "frame", "moving"};
    for (const auto& [n, v] : named)
        for (size_t k = 0; k < 5; ++k)
            if (n == kNames[k]) {
                if (pos.size() <= k) pos.resize(k + 1);
                pos[k] = v;
            }
    if (!pos.empty()) {
        Status refused;
        if (iconRefused(in, f, obj, "New", pos, std::vector<Value>(5), pos[0], true, refused)) return refused;
    }
    auto d = pos.empty() || pos[0].isNull() ? nullptr : copyOf(in, pos[0]);
    if (!d) {
        d = std::make_shared<Data>();
        std::vector<uint8_t> bytes;
        const dmb::RscResource* r = pos.empty() ? nullptr : in.prog.resourceOf(pos[0]);
        // A file named as a picture that this server cannot read: Width() is 0.
        if (!pos.empty() && pictureName(r ? r->name : in.toText(pos[0])) && fileBytesOf(in, pos[0], bytes)) {
            d->unsized = true;
        } else if (!pos.empty() && !pos[0].isNull()) {  // a file that is not there: the icon exists but reads nothing
            d->dead = true;
            in.iconData[obj.datum()] = d;
            return in.raiseNative(f, obj, "New", posIn, {Value(), Value(), Value(), Value(), Value()},
                                  "bad icon operation");
        }
    }
    if (pos.empty() || pos[0].isNull()) {  // new /icon(): the recipe's empty-icon reference
        d->unsized = true;
        d->prog = {0x01, 0xff, 0xff, 0x00, 0x00, 0x01};
        d->progOk = pos.size() <= 1;
    }
    // icon(file, state, dir, frame, moving). The recipe names the state (null as the number 0) and the qualifiers
    // whether or not the icon carries them; moving without a state has no recorded shape.
    const bool stateStr = has(pos, 1) && pos[1].isString();
    const int dir = intArg(pos, 2, 0), frame = intArg(pos, 3, 0);
    if (has(pos, 1) || dir || frame || has(pos, 4)) {
        Step q(*d);
        if (stateStr)
            q.str(std::string(pos[1].str()->view()));
        else if (!has(pos, 1) && !has(pos, 4))
            q.u8(0x04).i32(0);
        else
            q.i32(0).fail();
        if (frame < 0 || frame > 255 || (dir && wireDir(dir) < 0)) q.fail();
        q.u8(0x40).u8(dir ? std::max(wireDir(dir), 0) : 0xff).u8(frame > 0 ? frame - 1 : 0xff);
        q.u8(has(pos, 4) ? (intArg(pos, 4, 0) != 0 ? 1 : 0) : 0xff);
        q.done();
    }
    // A state qualifier keeps the states of that name (a file may repeat one) and takes their name away. A state the
    // icon lacks leaves it whole and the other qualifiers unapplied; otherwise a state without that direction or frame,
    // or of the other kind of movement, is left out.
    const std::string want = stateStr ? std::string(pos[1].str()->view()) : std::string();
    if (!stateStr || d->states.empty() || d->find(want)) {
        const int moving = movingArg(pos, 4);
        std::erase_if(d->states, [&](const icon::State& s) {
            return (stateStr && s.name != want) || (moving >= 0 && s.movement != (moving != 0)) ||
                   (dir && (!Data::hasDir(s.dirs, dir) || (s.dirs == 1 && dir != 2))) || frame > s.frames;
        });
        if (stateStr || moving >= 0 || dir || frame > 0) d->file.reset();
        for (icon::State& s : d->states) {
            if (stateStr) s.name.clear();
            if (moving >= 0) s.movement = false;
            if (!dir && frame <= 0) continue;
            const std::vector<icon::State::Slot> old = s.slots();
            std::vector<icon::State::Slot> kept;
            const int nd = dir ? 1 : s.dirs, nf = frame > 0 ? 1 : s.frames;
            for (int g = 0; g < nf; ++g)
                for (int k = 0; k < nd; ++k) {
                    const size_t at = size_t(frame > 0 ? frame - 1 : g) * size_t(s.dirs) +
                                      size_t(dir ? Data::dirIndex(s.dirs, dir) : k);
                    if (at < old.size()) kept.push_back(old[at]);
                }
            s.setSlots(std::move(kept), nd, nf);
        }
    }
    d->states.shrink_to_fit();  // a one-state icon cut from a file of hundreds keeps room for none of the others
    in.iconData[obj.datum()] = std::move(d);
    return Status::Ok;
}

// ---- members -----------------------------------------------------------------------------------------------

Status iconMethod(Interp& in, Frame& f, const Value& recv, const std::string& name, std::vector<Value>& argsIn,
                  Value& out, bool& handled) {
    PackOnExit packGuard;
    handled = true;
    out = Value();
    for (const Value& a : argsIn) {
        Status refused;
        if (iconRefused(in, f, recv, name.c_str(), argsIn, {}, a, false, refused)) return refused;
    }
    auto it = in.iconData.find(recv.datum());
    Data* dp = it == in.iconData.end() ? nullptr : it->second.get();

    if (name == "Width" || name == "Height") {
        if (dp && dp->dead) return Status::Ok;
        out = Value::number(dp && !dp->unsized ? float(name == "Width" ? dp->w : dp->h) : 0.0f);
        return Status::Ok;
    }
    if (name == "IconStates") {
        if (dp && dp->dead) return Status::Ok;
        out = statesList(in, dp);
        return Status::Ok;
    }
    if (name == "GetPixel") {
        std::vector<Value> a = bindNames(in, argsIn, {"x", "y", "icon_state", "dir", "frame", "moving"});
        if (!dp || a.size() < 2) return Status::Ok;
        int x = toI32(numOf(a[0])), y = toI32(numOf(a[1]));
        const icon::Cell* c = nullptr;
        icon::State* s = dp->states.empty() ? nullptr : &dp->states[0];
        // No name, or the empty one, picks the state called "" when the icon has one (else the first).
        const std::string want = has(a, 2) && a[2].isString() ? std::string(a[2].str()->view()) : std::string();
        icon::State* named = dp->find(want, movingArg(a, 5));
        if (named || !want.empty()) s = named;
        if (s) {
            int dir = has(a, 3) && toI32(numOf(a[3])) ? toI32(numOf(a[3])) : 2;
            int fr = has(a, 4) && toI32(numOf(a[4])) > 0 ? toI32(numOf(a[4])) - 1 : 0;
            c = dp->cell(*s, dir, fr);
        }
        if (c) out = pixelString(in, c->at(x, y));
        return Status::Ok;
    }
    static const char* const kMembers[] = {"Blend", "DrawBox",   "Scale",     "Crop",         "Turn",  "Flip",
                                           "Shift", "SwapColor", "MapColors", "SetIntensity", "Insert"};
    if (std::find_if(std::begin(kMembers), std::end(kMembers), [&](const char* m) { return name == m; }) ==
        std::end(kMembers)) {
        handled = false;
        return Status::Ok;
    }
    if (!dp) return Status::Ok;  // a fresh `new /icon()` has nothing to edit
    recv.datum()->noteChanged();
    Data& d = *dp;
    if (name == "Blend") {
        std::vector<Value> a = bindNames(in, argsIn, {"icon", "function", "x", "y"});
        int modeNum = a.size() >= 2 ? toI32(numOf(a[1])) : int(icon::kAdd);
        const bool knownMode =
            modeNum >= int(icon::kAdd) && modeNum <= int(icon::kUnderlay);  // another leaves the icon be
        icon::Blend mode = knownMode ? icon::Blend(modeNum) : icon::kAdd;
        int x = a.size() >= 3 ? toI32(numOf(a[2])) : 1, y = a.size() >= 4 ? toI32(numOf(a[3])) : 1;
        if (a.empty() || a[0].isNull())
            return in.raiseNative(f, recv, "Blend", argsIn, {Value(), Value(), Value::number(1), Value::number(1)},
                                  "bad icon operation");
        std::shared_ptr<Data> other = copyOf(in, a[0]);
        if (other) {
            if (!firstCell(*other)) return Status::Ok;
            if (knownMode) {
                blendPaired(d, *other, mode, x - 1, y - 1);
                Step r(d);
                r.operand(*other);
                if (x != 1 || y != 1)
                    r.u8(0x4d).u8(wireBlend(mode)).i16(x).i16(y);
                else
                    r.u8(0x42).u8(wireBlend(mode));
                r.done();
            }
            return Status::Ok;
        }
        icon::Px col;
        bool alpha;
        if (a[0].isString() && icon::parseColor(std::string(a[0].str()->view()), col, alpha)) {
            if (knownMode) {
                d.eachCell([&](icon::Cell& c) { icon::blendColor(c, mode, col); });
                Step r(d);
                r.colour(col).u8(0x42).u8(wireBlend(mode));
                r.done();
            }
            return Status::Ok;
        }
        return in.raiseNative(f, recv, "Blend", argsIn, {Value(), Value(), Value::number(1), Value::number(1)},
                              "bad icon operation");
    }
    if (name == "DrawBox") {
        std::vector<Value> a = bindNames(in, argsIn, {"rgb", "x1", "y1", "x2", "y2"});
        ColorArg c = colorArg(a.empty() ? Value() : a[0]);
        if (!c.ok)
            return in.raiseNative(f, recv, "DrawBox", argsIn, {Value(), Value(), Value(), Value(), Value()},
                                  "bad icon operation");
        icon::Px col = c.isNull ? icon::Px{} : c.c;
        int x1 = intArg(a, 1, 0), y1 = intArg(a, 2, 0);
        int x2 = intArg(a, 3, x1), y2 = intArg(a, 4, y1);
        d.eachCell([&](icon::Cell& cell) { icon::drawBox(cell, col, x1, y1, x2, y2); });
        Step r(d);
        r.colour(col).u8(0x49).i16(x1).i16(y1).i16(x2).i16(y2);  // an omitted corner goes as its default
        if (!has(a, 1)) r.fail();
        r.done();
        return Status::Ok;
    }
    if (name == "Scale") {
        std::vector<Value> a = bindNames(in, argsIn, {"width", "height"});
        int w = intArg(a, 0, 0), h = intArg(a, 1, 0);
        if (!(w > 0 && h > 0) || int64_t(w) * h > icon::kMaxPixels)
            return in.raiseNative(f, recv, "Scale", argsIn, {Value(), Value()}, "bad icon operation");
        d.mapCells([&](const icon::Cell& c) { return icon::scaled(c, w, h); });
        d.w = w;
        d.h = h;
        Step r(d);
        r.u8(0x4b).i16(w).i16(h);
        r.done();
        return Status::Ok;
    }
    if (name == "Crop") {
        std::vector<Value> a = bindNames(in, argsIn, {"x1", "y1", "x2", "y2"});
        int x1 = intArg(a, 0, 0), y1 = intArg(a, 1, 0), x2 = intArg(a, 2, 0), y2 = intArg(a, 3, 0);
        if ((int64_t(std::abs(int64_t(x2) - x1)) + 1) * (int64_t(std::abs(int64_t(y2) - y1)) + 1) > icon::kMaxPixels)
            return in.raiseNative(f, recv, "Crop", argsIn, {Value(), Value(), Value(), Value()}, "bad icon operation");
        const int ow = d.w, oh = d.h;
        d.mapCells([&](const icon::Cell& c) { return icon::cropped(c, x1, y1, x2, y2); });
        syncSize(d);
        // The wire rectangle is half-open, top-down and 0-based.
        Step r(d);
        int lx = std::min(x1, x2), hx = std::max(x1, x2), ly = std::min(y1, y2), hy = std::max(y1, y2);
        if (lx < 1 || ly < 1 || hx > ow || hy > oh) r.fail();
        r.u8(0x4c).i16(lx - 1).i16(oh - hy).i16(hx).i16(oh - ly + 1);
        r.done();
        return Status::Ok;
    }
    if (name == "Turn") {
        std::vector<Value> a = bindNames(in, argsIn, {"angle"});
        if (a.empty() || !a[0].isNumber())
            return in.raiseNative(f, recv, "Turn", argsIn, {Value(), Value()}, "bad icon operation");
        double deg = numOf(a[0]);
        d.mapCells([&](const icon::Cell& c) { return icon::turned(c, deg); });
        Step r(d);
        r.u8(0x45).f32(float(deg));
        r.done();
        return Status::Ok;
    }
    if (name == "Flip") {
        std::vector<Value> a = bindNames(in, argsIn, {"dir"});
        if (a.empty() || !a[0].isNumber())
            return in.raiseNative(f, recv, "Flip", argsIn, {Value()}, "bad icon operation");
        int dir = intArg(a, 0, 0);
        d.mapCells([&](const icon::Cell& c) { return icon::flipped(c, dir); });
        Step r(d);
        r.u8(0x44).u8(std::max(wireDir(dir), 0));
        if (wireDir(dir) < 0) r.fail();
        r.done();
        return Status::Ok;
    }
    if (name == "Shift") {
        std::vector<Value> a = bindNames(in, argsIn, {"dir", "offset", "wrap"});
        int dir = intArg(a, 0, 0), off = intArg(a, 1, 0);
        bool wrap = intArg(a, 2, 0) != 0;
        d.mapCells([&](const icon::Cell& c) { return icon::shifted(c, dir, off, wrap); });
        Step r(d);
        r.u8(0x47).u8(std::max(wireDir(dir), 0)).i16(off).u8(wrap ? 1 : 0);
        if (wireDir(dir) < 0) r.fail();
        r.done();
        return Status::Ok;
    }
    if (name == "SwapColor") {
        std::vector<Value> a = bindNames(in, argsIn, {"old_rgb", "new_rgb"});
        ColorArg o = colorArg(a.empty() ? Value() : a[0]);
        if (!o.ok && !a.empty())
            return in.raiseNative(f, recv, "SwapColor", argsIn, {Value(), Value()}, "bad icon operation");
        ColorArg n = colorArg(a.size() > 1 ? a[1] : Value());
        if (!n.ok) return in.raiseNative(f, recv, "SwapColor", argsIn, {Value(), Value()}, "bad icon operation");
        const icon::Px oc = o.isNull ? icon::Px{} : o.c, nc = n.isNull ? icon::Px{} : n.c;
        const bool exact = o.hasAlpha || o.isNull;
        d.eachCell([&](icon::Cell& c) { icon::swapColor(c, oc, nc, exact); });
        Step r(d);
        r.colour(oc).colour(nc).u8(0x48).u8(exact ? 1 : 0);
        r.done();
        return Status::Ok;
    }
    if (name == "MapColors") {
        // The compiled stub indexes args[17..20] unconditionally once the length passes 12, so a 16-number call
        // fails inside the proc and leaves the icon alone.
        if (argsIn.size() == 16 && argsIn[0].isNumber())
            return in.raiseNative(f, recv, "MapColors", argsIn, {}, "list index out of bounds");
        float m[20];
        if (argsIn.empty()) {
            std::fill(m, m + 20, 0.0f);
            m[15] = 1;
        } else if (!mapColorsMatrix(argsIn, m)) {
            return Status::Ok;
        }
        d.eachCell([&](icon::Cell& c) { icon::mapColors(c, m); });
        // 9 or 12 numbers, or 3 or 4 colours (rgb rows and a constant), go as 12; 20 numbers or 5 colours as 20.
        Step r(d);
        const size_t n = argsIn.size();
        const bool colours = n && !argsIn[0].isNumber();
        if (!colours && (n == 9 || n == 12 || n == 20)) {
            r.u8(0x4a).u8(n == 20 ? 20 : 12);
            for (size_t i = 0; i < (n == 20 ? 20u : 12u); ++i) r.f32(i < n ? numOf(argsIn[i]) : 0.0f);
        } else if (colours && (n == 3 || n == 4)) {
            r.u8(0x4a).u8(12);
            for (size_t i = 0; i < 12; ++i) r.f32(m[(i / 3 == 3 ? 16 : i / 3 * 4) + i % 3]);
        } else if (colours && n == 5) {
            r.u8(0x4a).u8(20);
            for (size_t i = 0; i < 20; ++i) r.f32(m[i]);
        } else {
            r.fail();
        }
        r.done();
        return Status::Ok;
    }
    if (name == "SetIntensity") {
        float r = argsIn.empty() ? 0.0f : numOf(argsIn[0]);
        if (r < 0) return Status::Ok;
        auto factor = [&](size_t i) {
            if (i >= argsIn.size() || argsIn[i].isNull()) return r;
            float v = numOf(argsIn[i]);
            return v >= 0 ? v : r;
        };
        float g = factor(1), b = factor(2);
        d.eachCell([&](icon::Cell& c) { icon::setIntensity(c, r, g, b); });
        Step step(d);
        step.u8(0x43).f32(r).f32(g).f32(b);
        step.done();
        return Status::Ok;
    }
    // Insert
    std::vector<Value> a = bindNames(in, argsIn, {"new_icon", "icon_state", "dir", "frame", "moving", "delay"});
    if (!a.empty() && a[0].isNumber())
        return in.raiseNative(f, recv, "Insert", argsIn, {Value(), Value(), Value(), Value(), Value(), Value()},
                              "bad icon operation");
    std::shared_ptr<Data> src;
    const bool inserted = insertInto(in, d, a, src);
    Step r(d);
    const int idir = intArg(a, 2, 0), iframe = intArg(a, 3, 0);
    const double delay = has(a, 5) ? numOf(a[5]) : 0.0;
    const bool stateStr = a.size() > 1 && a[1].isString();
    if (!inserted || !src || (!stateStr && has(a, 1)) || (idir && wireDir(idir) < 0) || iframe < 0 || iframe > 255 ||
        delay != std::floor(delay) || std::fabs(delay) > 1e9) {
        r.fail();
    } else {
        r.operand(*src);
        if (stateStr)
            r.str(std::string(a[1].str()->view()));
        else
            r.u8(0x04).i32(0);  // a null state is the number 0
        r.u8(0x41);
        r.u8(idir ? wireDir(idir) : 0xff).u8(iframe ? iframe - 1 : 0xff).u8(has(a, 4) && intArg(a, 4, 0) ? 1 : 0);
        r.i32(int32_t(delay));
    }
    r.done();
    return Status::Ok;
}

// FNV-1a over an icon's sheet: equal icons give equal keys.
static uint64_t contentKey(const Data& d) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](const void* p, size_t n) {
        const auto* b = static_cast<const uint8_t*>(p);
        for (size_t i = 0; i < n; ++i) h = (h ^ b[i]) * 1099511628211ull;
    };
    mix(&d.w, sizeof d.w);
    mix(&d.h, sizeof d.h);
    for (const icon::State& st : d.states) {
        mix(st.name.data(), st.name.size() + 1);
        mix(&st.dirs, sizeof st.dirs);
        mix(&st.frames, sizeof st.frames);
        mix(&st.loop, sizeof st.loop);
        const uint8_t flags = uint8_t(st.movement) | uint8_t(st.rewind) << 1;
        mix(&flags, 1);
        mix(st.delays.data(), st.delays.size() * sizeof(float));
        mix(st.hotspot.data(), st.hotspot.size() * sizeof(int));
        for (const icon::CellPtr& c : st.cells) {
            if (!c) {
                mix("", 1);
                continue;
            }
            mix(&c->w, sizeof c->w);
            mix(&c->h, sizeof c->h);
            const std::vector<uint8_t>& px = std::as_const(*c).pixels();
            mix(px.data(), px.size());
        }
    }
    return h;
}

// `icon <op> x` for + - * / & |: a new icon (the receiver itself for the compound form) blended with an icon
// operand or a colour, or with its colours scaled by a number.
bool iconArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out, Status& st) {
    PackOnExit packGuard;
    if (kind != AK_ADD && kind != AK_SUB && kind != AK_MUL && kind != AK_DIV && kind != AK_AND && kind != AK_OR)
        return false;
    const bool datum = isIconDatum(in, a);
    const bool cached = in.prog.isResource(a) && a.immediateId() >= Program::kIconCacheBase;
    if (!datum && !cached && !in.prog.resourceOf(a)) return false;
    st = Status::Ok;
    if (kind == AK_DIV) {
        if (!b.isNumber()) {
            st = in.raiseText(
                f, "Undefined operation: " + in.dmOperand(a) + (compound ? " /= " : " / ") + in.dmOperand(b));
            return true;
        }
        if (b.num() == 0) {
            st = in.raise(f, "Division by zero");
            return true;
        }
    }
    // A resource blended with a number, a colour or another resource always makes the same sheet. A derived resource
    // is keyed by the sheet it names (equal sheets share one, and iconCache keeps every one alive).
    Interp::IconOpKey memoKey{a.bits(), 0, kind};
    bool memo = !datum && in.prog.isResource(a);
    if (memo && cached) {
        auto src = in.iconCache.find(a.immediateId());
        memoKey.src = src == in.iconCache.end() ? 0 : reinterpret_cast<uintptr_t>(src->second.get());
        memoKey.kind += 64;
        memo = memoKey.src != 0;
    }
    if (memo) {
        icon::Px col;
        bool alpha;
        if (kind == AK_DIV || (kind == AK_MUL && b.isNumber())) {
            memoKey.operand = b.bits();
        } else if (in.prog.isResource(b)) {
            memoKey.operand = b.bits();
            memoKey.kind += 16;
        } else if (b.isString() && b.str()->len() && b.str()->view()[0] == '#' &&
                   !in.prog.resourceOf(in.prog.resourceByName(b.str()->view())) &&
                   icon::parseColor(std::string(b.str()->view()), col, alpha)) {
            memoKey.operand = uint64_t(col.r) | uint64_t(col.g) << 8 | uint64_t(col.b) << 16 | uint64_t(col.a) << 24;
            memoKey.kind += 32;
        } else {
            memo = false;
        }
    }
    if (memo) {
        auto hit = in.iconOpMemo.find(memoKey);
        if (hit != in.iconOpMemo.end()) {
            uint32_t id = in.prog.newIconCache();
            in.iconCache[id] = hit->second;
            out = Value::immediate(Tag(Program::kResourceTag), id);
            return true;
        }
    }
    std::shared_ptr<Data> d = copyOf(in, a);
    if (!d) {
        st = in.raise(f, "bad icon operation");
        return true;
    }
    if (kind == AK_DIV || (kind == AK_MUL && b.isNumber())) {
        double k = b.num();
        if (kind == AK_DIV) k = 1 / k;
        d->eachCell([&](icon::Cell& c) { icon::scaleRgb(c, k); });
        Step r(*d);
        r.u8(0x43).f32(float(k)).f32(float(k)).f32(float(k));
        r.done();
    } else {
        icon::Blend mode = kind == AK_ADD   ? icon::kAdd
                           : kind == AK_SUB ? icon::kSubtract
                           : kind == AK_MUL ? icon::kMultiply
                           : kind == AK_AND ? icon::kAnd
                                            : icon::kOr;
        std::shared_ptr<Data> other = copyOf(in, b);
        icon::Px col;
        bool alpha;
        if (other) {
            if (firstCell(*other)) {  // an empty icon blends as nothing
                blendPaired(*d, *other, mode, 0, 0);
                Step r(*d);
                r.operand(*other).u8(0x42).u8(wireBlend(mode));
                r.done();
            }
        } else if (b.isString() && icon::parseColor(std::string(b.str()->view()), col, alpha)) {
            d->eachCell([&](icon::Cell& c) { icon::blendColor(c, mode, col); });
            Step r(*d);
            r.colour(col).u8(0x42).u8(wireBlend(mode));
            r.done();
        } else {
            st = in.raise(f, "bad icon operation");
            return true;
        }
    }
    if (compound && datum) {
        a.datum()->noteChanged();
        in.iconData[a.datum()] = std::move(d);
        out = a;
        return true;
    }
    if (!datum) {  // an icon file's result is a nameless resource, not an /icon
        // Every result is a new resource (two equal operations do not compare equal), but equal sheets share one copy.
        std::weak_ptr<Data>& shared = in.iconCacheByKey[contentKey(*d)];
        std::shared_ptr<Data> keep = shared.lock();
        if (!keep) shared = keep = std::move(d);
        if (memo) {
            if (in.iconOpMemo.size() >= 16384) in.iconOpMemo.clear();
            in.iconOpMemo.emplace(memoKey, keep);
        }
        uint32_t id = in.prog.newIconCache();
        in.iconCache[id] = std::move(keep);
        out = Value::immediate(Tag(Program::kResourceTag), id);
        return true;
    }
    Value n = in.instantiate(in.typeOf(a));
    in.iconData[n.datum()] = std::move(d);
    out = std::move(n);
    return true;
}

uint64_t iconDatumKey(Interp& in, const Value& v) {
    PackOnExit packGuard;
    if (!isIconDatum(in, v)) return 0;
    auto it = in.iconData.find(v.datum());
    return it == in.iconData.end() ? 0 : contentKey(*it->second) | 1;
}

// The compiled file an icon is when nothing was done to it, else null.
static Value untouchedFile(Interp& in, const Data& d) {
    if (!d.progOk || d.prog.size() != 6 || d.prog[0] != 0x01 || d.prog[5] != 0x08) return Value();
    const uint32_t ord =
        uint32_t(d.prog[1]) | uint32_t(d.prog[2]) << 8 | uint32_t(d.prog[3]) << 16 | uint32_t(d.prog[4]) << 24;
    const Value file = Value::immediate(Tag(Program::kResourceTag), ord);
    return in.prog.resourceOf(file) ? file : Value();
}

bool iconFileBytes(Interp& in, const Value& v, std::vector<uint8_t>& out) {
    PackOnExit packGuard;
    std::shared_ptr<Data> d;
    if (in.prog.isResource(v) && v.immediateId() >= Program::kIconCacheBase) {
        auto it = in.iconCache.find(v.immediateId());
        if (it != in.iconCache.end()) d = it->second;
    } else if (isIconDatum(in, v)) {
        auto it = in.iconData.find(v.datum());
        if (it != in.iconData.end()) d = it->second;
    } else {
        return false;
    }
    if (d && d->file) {
        out = *d->file;
    } else if (const Value same = d ? untouchedFile(in, *d) : Value(); !same.isNull() && in.prog.rsc) {
        auto bytes = in.prog.rsc->bytes(*in.prog.resourceOf(same));
        out.assign(bytes.begin(), bytes.end());
    } else if (d && d->w > 0 && d->h > 0) {
        out = icon::writeDmi(*d);
    } else {  // an icon with no size is a blank tile
        Data blank;
        blank.w = blank.h = std::max(1, in.iconSize());
        out = icon::writeDmi(blank);
    }
    return true;
}

// The recipe body that rebuilds an /icon (or a derived-icon resource) from the world's compiled files; false when
// some step on the way has no recorded shape and the pixels have to be sent instead.
bool iconProgram(Interp& in, const Value& v, std::vector<uint8_t>& prog) {
    const Data* d = nullptr;
    if (in.prog.isResource(v) && v.immediateId() >= Program::kIconCacheBase) {
        auto it = in.iconCache.find(v.immediateId());
        if (it != in.iconCache.end()) d = it->second.get();
    } else if (isIconDatum(in, v)) {
        auto it = in.iconData.find(v.datum());
        if (it != in.iconData.end()) d = it->second.get();
    }
    if (!d || !d->progOk) return false;
    prog = d->prog;
    return true;
}

// fcopy_rsc(icon): a snapshot of the icon as a nameless resource; later edits to the /icon do not reach it.
Value iconAsResource(Interp& in, const Value& v) {
    if (auto it = isIconDatum(in, v) ? in.iconData.find(v.datum()) : in.iconData.end(); it != in.iconData.end()) {
        // One that nothing was done to is the file it came from.
        if (const Value file = untouchedFile(in, *it->second); !file.isNull()) return file;
    }
    std::shared_ptr<Data> d = copyOf(in, v);
    if (!d) return Value();
    if (const Value file = untouchedFile(in, *d); !file.isNull()) return file;
    // The same steps, or without them the same picture, are the same resource.
    const uint64_t key =
        d->progOk ? std::hash<std::string_view>()({reinterpret_cast<const char*>(d->prog.data()), d->prog.size()})
                  : contentKey(*d);
    auto [at, fresh] = in.iconSnapshots.try_emplace(key, 0);
    if (fresh) {
        at->second = in.prog.newIconCache();
        in.iconCache[at->second] = std::move(d);
    }
    return Value::immediate(Tag(Program::kResourceTag), at->second);
}

// Whether a name is that of a picture file. The compiler sorts resources by it.
static bool pictureName(const std::string& name) {
    const size_t dot = name.rfind('.');
    if (dot == std::string::npos) return false;
    std::string ext = name.substr(dot + 1);
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    return ext == "dmi" || ext == "png" || ext == "gif" || ext == "bmp" || ext == "jpg" || ext == "jpeg";
}

bool resourceIsIcon(Interp& in, const dmb::RscResource& r) {
    if (!pictureName(r.name)) return false;
    if (r.kind == "icon" || !in.prog.rsc) return true;
    const auto b = in.prog.rsc->bytes(r);
    auto starts = [&](std::string_view magic) {
        return b.size() >= magic.size() && std::memcmp(b.data(), magic.data(), magic.size()) == 0;
    };
    return starts("\x89PNG") || starts("GIF8") || starts("BM") || starts("\xff\xd8");
}

// What an icon var keeps of a file(): the picture as it is now, null for a file that is not there.
Value fileAsIcon(Interp& in, const Value& v) {
    std::vector<uint8_t> bytes;
    if (in.givenName(v)) return v;
    if (in.security != SecurityLevel::Trusted && !diskViolation(in.security, in.filePath(v)).empty()) return v;
    if (!fileBytesOf(in, v, bytes)) return Value();
    const Value same = in.prog.resourceValue(contentId(bytes));
    if (in.prog.resourceOf(same)) return same;
    if (!pictureName(in.filePath(v))) return v;
    const Value r = iconAsResource(in, v);
    if (r.isNull()) return v;
    if (r.immediateId() >= Program::kIconCacheBase) in.copiedIcons.insert(r.immediateId());
    return r;
}

bool iconIsIcon(Interp& in, const Value& v) { return isIconDatum(in, v); }
bool iconIsPicture(Interp& in, const Value& v) {
    std::vector<uint8_t> bytes;
    Data d;
    return fileBytesOf(in, v, bytes) && !bytes.empty() && icon::parse(bytes, d);
}

// ---- /generator ----------------------------------------------------------------------------------------------

namespace {
using Gen = Interp::GeneratorState;
constexpr uint32_t kMaxGeneratorNodes = 4096;  // an expression is walked at every draw

// A colour as four numbers of 0 to 255; false for anything else.
bool generatorColour(const Value& v, std::vector<float>& c) {
    icon::Px p{0, 0, 0, 255};
    bool hasAlpha = false;
    if (!v.isString() || !icon::parseColor(std::string(v.str()->view()), p, hasAlpha)) return false;
    c = {float(p.r), float(p.g), float(p.b), hasAlpha ? float(p.a) : 255.0f};
    return true;
}

std::string colourName(const std::vector<float>& c) {
    int n[4];
    for (size_t k = 0; k < 4; ++k) n[k] = static_cast<int>(std::clamp(c[k], 0.0f, 255.0f));
    char b[12];
    std::snprintf(b, sizeof b, n[3] == 255 ? "#%02x%02x%02x" : "#%02x%02x%02x%02x", n[0], n[1], n[2], n[3]);
    return b;
}

std::string numbersText(const float* c) {
    return "list(" + formatNum(c[0]) + "," + formatNum(c[1]) + "," + formatNum(c[2]) + ")";
}

// The two or three numbers of a vector or a list; false for anything else.
bool threeNumbers(Interp& in, const Value& v, float (&c)[3], int& len) {
    c[0] = c[1] = c[2] = 0;
    if ((len = vectorParts(in, v, c))) return true;
    if (!v.isList()) return false;
    len = std::min(3, static_cast<int>(v.list()->size()));
    for (int k = 0; k < len; ++k) c[k] = numOf(v.list()->at(static_cast<uint32_t>(k)));
    return true;
}
}  // namespace

Status generatorConstruct(Interp& in, Frame& f, const Value& obj, const std::vector<Value>& pos) {
    Gen g;
    if (!pos.empty() && pos[0].isString()) g.kind = std::string(pos[0].str()->view());
    if (pos.size() > 1) g.a = pos[1];
    if (pos.size() > 2) g.b = pos[2];
    if (pos.size() > 3) g.randType = toI32(numOf(pos[3]));
    if (g.randType < 0 || g.randType > 3) g.randType = 0;
    static const std::set<std::string> kinds = {"num", "vector", "box", "color", "circle", "sphere", "square", "cube"};
    if (!kinds.count(g.kind)) return in.raiseText(f, "unknown generator type " + g.kind);
    if (float c[3]; g.kind == "vector" || g.kind == "box")
        for (Value* v : {&g.a, &g.b}) {
            int len;
            if (!threeNumbers(in, *v, c, len)) return in.raise(f, "expected vector or list");
            *v = makeVector(in, c[0], c[1], c[2], len == 3 ? 3 : 2);  // a list may change later
        }
    in.generators[obj.datum()] = std::move(g);
    return Status::Ok;
}

namespace {
std::string generatorShown(Interp& in, const Gen& g) {
    if (g.op == 'n') return g.left->op ? "-(" + generatorShown(in, *g.left) + ")" : "-" + generatorShown(in, *g.left);
    if (g.op == 't') return "turn(" + generatorShown(in, *g.left) + ", " + g.shown + ")";
    if (g.op) {
        auto side = [&](const Gen& s, bool right) {
            const bool sum = s.op == '+' || s.op == '-', product = s.op == '*' || s.op == '/';
            const bool wrap = g.op == '+' || g.op == '-' ? right && (sum || product) : sum || (right && product);
            return wrap ? "(" + generatorShown(in, s) + ")" : generatorShown(in, s);
        };
        return side(*g.left, false) + " " + g.op + " " + (g.right ? side(*g.right, true) : g.shown);
    }
    const bool shape = g.kind == "vector" || g.kind == "box", color = g.kind == "color";
    auto part = [&](const Value& v) -> std::string {
        if (color) {
            std::vector<float> c{0, 0, 0, 255};
            generatorColour(g.a, c);
            return "\"" + colourName(c) + "\"";
        }
        float c[3];
        int len;
        if (!shape || !threeNumbers(in, v, c, len)) return formatNum(numOf(v));
        return numbersText(c);
    };
    static const char* const kRand[] = {"UNIFORM_RAND", "NORMAL_RAND", "LINEAR_RAND", "SQUARE_RAND"};
    return "generator(\"" + g.kind + "\", " + part(g.a) + ", " + part(g.b) + ", " + kRand[g.randType & 3] + ")";
}

bool generatorOperand(Interp& in, const Value& v, Gen& g) {
    float c[3];
    int len;
    if (v.isString()) {
        if (!generatorColour(v, g.by)) return false;
        g.shown = "\"" + colourName(g.by) + "\"";
    } else if (isMatrix(in, v)) {
        const Aff m = affOf(in, v);
        g.by.assign(20, 0.0f);
        for (size_t k = 0; k < 2; ++k)
            for (size_t row = 0; row < 3; ++row) g.by[(row == 2 ? 4 : row) * 4 + k] = m[k * 3 + row];
    } else if (v.isList() && v.list()->size() > 3) {  // rows of three or four, with or without the row that is added
        const uint32_t n = v.list()->size(), wide = n % 4 == 0 && n != 12 ? 4 : 3;
        if (n != 9 && n != 12 && n != 16 && n != 20) return false;
        g.by.assign(20, 0.0f);
        g.by[15] = 1;
        for (uint32_t k = 0; k < n; ++k) {
            const uint32_t row = k / wide;
            g.by[(wide == 3 && row == 3 ? 4 : row) * 4 + k % wide] = numOf(v.list()->at(k));
        }
    } else if (threeNumbers(in, v, c, len)) {
        if (len < 2) return false;
        g.by.assign(c, c + 3);
        g.shown = numbersText(c);
    } else {  // anything else counts as 0 and shows as nothing
        g.by.assign(1, numOf(v));
        if (v.isNumber()) g.shown = formatNum(v.num());
    }
    if (g.by.size() == 20) {
        g.shown = "list(";
        for (size_t k = 0; k < 20; ++k) g.shown += (!k ? "" : k % 4 ? ", " : ",") + formatNum(g.by[k]);
        g.shown += ")";
    }
    return true;
}

const Gen* generatorOf(Interp& in, const Value& v) {
    if (in.generators.empty() || !v.isHeap() || v.isString() || v.isList()) return nullptr;
    auto it = in.generators.find(v.datum());
    return it == in.generators.end() ? nullptr : &it->second;
}

Value newGenerator(Interp& in, Gen g) {
    Value v = in.instantiate(in.prog.typeByPath("/generator"));
    in.generators[v.datum()] = std::move(g);
    return v;
}
}  // namespace

std::string generatorText(Interp& in, const Datum* d) {
    auto it = in.generators.find(d);
    return it == in.generators.end() ? "/generator" : generatorShown(in, it->second);
}

bool generatorNeg(Interp& in, const Value& v, Value& out) {
    const Gen* g = generatorOf(in, v);
    if (!g) return false;
    Gen n;
    n.kind = g->kind, n.op = 'n', n.nodes = g->nodes + 1;
    n.left = std::make_shared<Gen>(*g);
    out = n.nodes > kMaxGeneratorNodes ? Value() : newGenerator(in, std::move(n));
    return true;
}

// A generator on the left of + - * / makes a new one, or changes the left one if the operator is compound.
bool generatorArith(Interp& in, Frame& f, int kind, const Value& a, const Value& b, bool compound, Value& out) {
    const Gen* g = generatorOf(in, a);
    if (!g) return false;
    const Gen* r = generatorOf(in, b);
    const bool square = kind == AK_POW && b.isNumber() && b.num() == 2;
    if (kind != AK_ADD && kind != AK_SUB && kind != AK_MUL && kind != AK_DIV && !square) return false;
    out = Value();
    Gen n;
    n.kind = g->kind;
    n.op = kind == AK_ADD ? '+' : kind == AK_SUB ? '-' : kind == AK_DIV ? '/' : '*';
    if (square) r = g;
    if (kind == AK_DIV && (!b.isNumber() || b.num() == 0)) {
        // The native operator reports the error and returns to the caller's try block.
        std::string message = "Division by zero";
        if (!b.isNumber()) {
            std::string shown = faultText(generatorShown(in, *g));
            if (shown.size() > 30) shown.replace(30, std::string::npos, "...");
            message = "Undefined operation: " + shown + (compound ? " /= " : " / ") + in.dmOperand(b);
        }
        if (compound) out = a;
        ++in.stats.faults;
        in.reportFault(&f, message);
        return true;
    }
    n.nodes = g->nodes + 1 + (r ? r->nodes : 0);
    if (n.nodes > kMaxGeneratorNodes) return true;
    if (!r && !generatorOperand(in, b, n)) return true;
    n.left = std::make_shared<Gen>(*g);
    if (r) n.right = r == g ? n.left : std::make_shared<Gen>(*r);
    if (compound) {
        in.generators[a.datum()] = std::move(n);
        out = a;
    } else {
        out = newGenerator(in, std::move(n));
    }
    return true;
}

// A vector generator's Rand(): a point on the line A..B ("vector"), in the box they span ("box"), or in a ring between
// two sizes (circle and sphere by radius, square and cube by half side). A "color" one blends its two colours.
Status generatorShape(Interp& in, const Interp::GeneratorState& g, Value& out) {
    auto u = [&](double lo, double hi) { return lo + (hi - lo) * double(in.randomFloat().num()); };
    if (Gen x, y; g.kind == "color" && g.a.isList() && g.b.isList() && generatorOperand(in, g.a, x) &&
                  generatorOperand(in, g.b, y) && x.by.size() == 20 && y.by.size() == 20) {  // two colour matrices
        const float t = in.randomFloat().num();
        out = makeList(in);
        for (size_t k = 0; k < 20; ++k) out.list()->append(Value::number(x.by[k] + (y.by[k] - x.by[k]) * t));
        return Status::Ok;
    }
    if (g.kind == "color") {
        out = blendColours(in, g.a, g.b, in.randomFloat().num());
        return Status::Ok;
    }
    double a[3] = {0, 0, 0}, b[3] = {0, 0, 0}, v[3] = {0, 0, 0};
    int len = 2;
    for (int side = 0; side < 2; ++side) {
        const Value& p = side ? g.b : g.a;
        for (int k = 0; k < 3; ++k) {
            Value c;
            if (p.isList() && p.list()->size() > static_cast<uint32_t>(k))
                c = p.list()->at(static_cast<uint32_t>(k));
            else if (!isVector(in, p) || !vectorAt(in, p, k + 1, c))
                continue;
            (side ? b : a)[k] = numOf(c);
            len = std::max(len, k + 1);
        }
    }
    if (g.kind == "vector") {
        const double t = u(0, 1);
        for (int k = 0; k < 3; ++k) v[k] = a[k] + (b[k] - a[k]) * t;
    } else if (g.kind == "box") {
        for (int k = 0; k < 3; ++k) v[k] = u(a[k], b[k]);
    } else {
        const bool round = g.kind == "circle" || g.kind == "sphere", solid = g.kind == "sphere" || g.kind == "cube";
        if (!round && g.kind != "square" && !solid) return Status::Ok;
        len = solid ? 3 : 2;
        const double inner = std::fabs(numOf(g.a)), outer = std::fabs(numOf(g.b));
        const double lo = std::min(inner, outer), hi = std::max(inner, outer);
        double size = 0;
        if (hi > 0) {
            for (int tries = 0; tries < 256; ++tries) {
                size = 0;
                for (int k = 0; k < len; ++k) {
                    v[k] = u(-hi, hi);
                    size = round ? size + v[k] * v[k] : std::max(size, std::fabs(v[k]));
                }
                if (round) size = std::sqrt(size);
                if (size > 0 && size <= hi && size >= lo) break;
            }
            if (size > 0 && (size < lo || size > hi))  // a thin ring: put the last draw on it
                for (int k = 0; k < len; ++k) v[k] *= u(lo, hi) / size;
        }
    }
    out = makeVector(in, float(v[0]), float(v[1]), float(v[2]), len);
    return Status::Ok;
}

// Rand() of a "num" generator over A..B. Uniform is flat and normal a truncated Gaussian at sigma span/5. Linear and
// square weigh a point by its distance from zero, in the direction the range runs: with m = min(A, B) and M = max(A, B)
// the weight at A is m and at B is M (linear), or their squares; so (2, 4) leans to 4 with density proportional to v,
// and (10, 0.2) leans to 0.2.
Status generatorLeaf(Interp& in, const Gen& g, Value& out) {
    if (g.kind != "num") return generatorShape(in, g, out);
    const double A = numOf(g.a), B = numOf(g.b);
    const double lo = std::min(A, B), hi = std::max(A, B), span = hi - lo;
    double v = A;
    auto u = [&] { return double(in.randomFloat().num()); };
    if (span != 0) {
        switch (g.randType) {
            case 2:
            case 3: {
                double t;
                if (lo >= 0) {
                    t = g.randType == 2 ? (std::sqrt(lo * lo + (hi * hi - lo * lo) * u()) - lo) / span
                                        : (std::cbrt(lo * lo * lo + (hi * hi * hi - lo * lo * lo) * u()) - lo) / span;
                } else {  // a range below zero has no weight to lean on: a density rising from A
                    t = g.randType == 2 ? std::sqrt(u()) : std::cbrt(u());
                }
                v = A + (B - A) * t;
                break;
            }
            case 1: {
                double mid = (lo + hi) / 2, sigma = span / 5;
                v = mid;
                for (int i = 0; i < 64; ++i) {
                    double u1 = u();
                    if (u1 <= 0) u1 = 1e-7;
                    double gauss = std::sqrt(-2 * std::log(u1)) * std::cos(2 * M_PI * u());
                    double c = mid + sigma * gauss;
                    if (c >= lo && c <= hi) {
                        v = c;
                        break;
                    }
                }
                break;
            }
            default: v = A + (B - A) * u();
        }
    }
    out = Value::number(float(v));
    return Status::Ok;
}

namespace {
// What an operand is while an expression is worked out: one number for all its parts, or three or four of them.
struct Drawn {
    float c[4] = {0, 0, 0, 0};
    bool single = false, colour = false;
};

void generatorApply(char op, Drawn& x, const Drawn& y) {
    if (x.colour && !y.colour && !y.single) return;
    // Between a colour and numbers the colour counts from 0 to 1.
    const float scale = y.colour && !x.colour ? 1 / 255.0f : 1;
    for (int k = 0; k < 3; ++k) {
        const float r = y.c[k] * scale;
        if (op == '*') x.c[k] = x.colour && y.colour ? x.c[k] * x.c[k] / 255 : x.c[k] * r;
        if (op == '/') x.c[k] /= r;
        if (op == '+') x.c[k] += r;
        if (op == '-') x.c[k] -= r;
    }
    if (x.colour && y.colour) x.c[3] = op == '*' ? x.c[3] * y.c[3] / 255 : std::min(x.c[3], y.c[3]);
    x.single = x.single && y.single;
}

Drawn generatorDraw(Interp& in, const Gen& g) {
    Drawn x;
    if (!g.op) {
        Value v;
        generatorLeaf(in, g, v);
        std::vector<float> c;
        if (v.isNumber()) {
            x.single = true;
            x.c[0] = x.c[1] = x.c[2] = v.num();
        } else if (float p[3]; vectorParts(in, v, p)) {
            std::copy(p, p + 3, x.c);
        } else if (generatorColour(v, c)) {
            x.colour = true;
            std::copy(c.begin(), c.end(), x.c);
        }
        return x;
    }
    x = generatorDraw(in, *g.left);
    if (g.op == 'n') {
        for (int k = 0; k < 3; ++k) x.c[k] = -x.c[k];
    } else if (g.op == 't') {
        if (!x.single && !x.colour) turnPoint(x.c[0], x.c[1], g.by[0]);
    } else if (g.right) {
        generatorApply(g.op, x, generatorDraw(in, *g.right));
    } else if (g.by.size() == 20) {
        const Drawn from = x;
        for (size_t k = 0; k < 3; ++k) {
            x.c[k] = g.by[16 + k] * (from.colour ? 255.0f : 1.0f);
            for (size_t row = 0; row < 3; ++row) x.c[k] += from.c[row] * g.by[row * 4 + k];
        }
        x.single = false;
    } else {
        Drawn y;
        y.single = g.by.size() == 1;
        y.colour = g.by.size() == 4;
        for (size_t k = 0; k < 4; ++k) y.c[k] = y.single ? g.by[0] : k < g.by.size() ? g.by[k] : 0;
        generatorApply(g.op, x, y);
    }
    return x;
}
}  // namespace

Status generatorMethod(Interp& in, Frame& f, const Value& recv, const std::string& name, std::vector<Value>& args,
                       Value& out, bool& handled) {
    handled = name == "Rand" || name == "Turn";
    out = Value::number(0);
    const Gen* g = handled ? generatorOf(in, recv) : nullptr;
    if (!g) return Status::Ok;
    if (name == "Turn") {  // turns what is drawn; the generator itself is the answer
        if (args.empty() || !args[0].isNumber()) {
            std::string shown = faultText(generatorShown(in, *g));
            if (shown.size() > 30) shown.replace(30, std::string::npos, "...");
            return in.raiseText(f, "number required for 2nd argument: turn(" + shown + ", " +
                                       in.dmOperand(args.empty() ? Value() : args[0]) + ")");
        }
        Gen n;
        n.kind = g->kind, n.op = 't', n.nodes = g->nodes + 1;
        n.by = {args[0].num()};
        n.shown = formatNum(args[0].num());
        n.left = std::make_shared<Gen>(*g);
        if (n.nodes <= kMaxGeneratorNodes) in.generators[recv.datum()] = std::move(n);
        out = recv;
        return Status::Ok;
    }
    if (!g->op) return generatorLeaf(in, *g, out);
    const Gen held = *g;
    const Drawn x = generatorDraw(in, held);
    if (held.kind == "color") {
        out = in.str(colourName({x.c[0], x.c[1], x.c[2], x.c[3]}));
    } else if (held.kind == "num") {  // of three numbers, the one furthest from 0
        out = Value::number(x.single ? x.c[0] : std::max({std::fabs(x.c[0]), std::fabs(x.c[1]), std::fabs(x.c[2])}));
    } else {
        out = makeVector(in, x.c[0], x.c[1], x.c[2], 3);
    }
    return Status::Ok;
}

// icon_states(I): the state names of anything icon-shaped, associative like IconStates().
bool iconStatesOf(Interp& in, const Value& v, Value& out) {
    PackOnExit packGuard;
    std::shared_ptr<Data> d = copyOf(in, v);
    out = statesList(in, d.get());
    return d != nullptr;
}

// turn(I, angle): a new icon with the rotated pixels; the receiver is untouched.
bool iconTurn(Interp& in, const Value& v, float angle, Value& out) {
    PackOnExit packGuard;
    if (!isIconDatum(in, v)) return false;
    auto it = in.iconData.find(v.datum());
    if (it == in.iconData.end()) return false;
    Value n = in.instantiate(in.typeOf(v));
    auto d = std::make_shared<Data>(*it->second);
    d->mapCells([&](const icon::Cell& c) { return icon::turned(c, angle); });
    Step r(*d);
    r.u8(0x45).f32(angle);
    r.done();
    in.iconData[n.datum()] = std::move(d);
    out = std::move(n);
    return true;
}

}  // namespace within::vm
