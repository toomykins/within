// The GIF reader behind icon::parse. A GIF is one unnamed state the size of the logical screen, a frame for each image
// block, composited.
#include <algorithm>
#include <array>
#include <cstring>

#include "icon.h"

namespace within::vm::icon {

namespace {

struct Reader {
    std::span<const uint8_t> d;
    size_t p = 0;
    bool ok = true;
    int u8() {
        if (p >= d.size()) {
            ok = false;
            return 0;
        }
        return d[p++];
    }
    int u16() {
        int a = u8();
        return a | u8() << 8;
    }
    std::span<const uint8_t> take(size_t n) {
        if (!ok || n > d.size() - p) {
            ok = false;
            return {};
        }
        p += n;
        return d.subspan(p - n, n);
    }
    // Sub-blocks up to the empty one that ends them.
    std::vector<uint8_t> blocks() {
        std::vector<uint8_t> out;
        while (int n = u8()) {
            auto b = take(size_t(n));
            out.insert(out.end(), b.begin(), b.end());
        }
        return out;
    }
};

using Palette = std::vector<Px>;

Palette readPalette(Reader& r, int flags) {
    Palette pal;
    auto b = r.take((size_t(2) << (flags & 7)) * 3);
    for (size_t i = 0; i + 2 < b.size(); i += 3) pal.push_back({b[i], b[i + 1], b[i + 2], 255});
    return pal;
}

// Variable-width LZW, least significant bit first. True only if it gives exactly n indices.
bool lzw(std::span<const uint8_t> in, int literal, size_t n, std::vector<uint8_t>& out) {
    struct Entry {
        int16_t prefix;
        uint8_t last, first;
    };
    const int clear = 1 << literal, end = clear + 1;
    std::vector<Entry> table(4096);
    for (int i = 0; i < clear; ++i) table[size_t(i)] = {-1, uint8_t(i), uint8_t(i)};
    int next = end + 1, width = literal + 1, prev = -1, bits = 0;
    uint32_t acc = 0;
    size_t at = 0;
    out.clear();
    for (;;) {
        for (; bits < width; bits += 8) {
            if (at >= in.size()) return false;
            acc |= uint32_t(in[at++]) << bits;
        }
        const int code = int(acc & ((1u << width) - 1));
        acc >>= width;
        bits -= width;
        if (code == end) return out.size() == n;
        if (code == clear) {
            next = end + 1;
            width = literal + 1;
            prev = -1;
            continue;
        }
        if (prev < 0) {
            if (code >= clear) return false;
        } else {
            if (code > next || (code == next && next >= 4096)) return false;
            if (next < 4096) {
                table[size_t(next)] = {int16_t(prev), table[size_t(code == next ? prev : code)].first,
                                       table[size_t(prev)].first};
                if (++next == 1 << width && width < 12) ++width;
            }
        }
        const size_t from = out.size();
        for (int c = code; c >= 0; c = table[size_t(c)].prefix) out.push_back(table[size_t(c)].last);
        if (out.size() > n) return false;
        std::reverse(out.begin() + std::ptrdiff_t(from), out.end());
        prev = code;
    }
}

}  // namespace

bool parseGif(std::span<const uint8_t> bytes, Data& d) {
    Reader r{bytes};
    r.take(6);
    d = Data();
    d.version = "gif";
    d.w = r.u16();
    d.h = r.u16();
    const int flags = r.u8(), background = r.u8();
    r.u8();
    if (!r.ok || d.w <= 0 || d.h <= 0 || d.w > 8192 || d.h > 8192) return false;
    Palette global;
    if (flags & 0x80) global = readPalette(r, flags);
    State st;
    st.frames = 0;
    st.loop = 1;  // without a loop count it plays once
    std::vector<uint8_t> canvas(size_t(d.w) * size_t(d.h) * 4, 0);
    int transparent = -1, disposal = 0, delay = 0;
    int64_t work = 0;
    for (;;) {
        const int kind = r.u8();
        if (!r.ok) return false;
        if (kind == 0x3b) break;
        if (kind == 0x21) {
            const int label = r.u8();
            if (label == 0xf9) {
                std::vector<uint8_t> b = r.blocks();
                if (b.size() != 4) return false;
                disposal = b[0] >> 2 & 7;
                delay = b[1] | b[2] << 8;
                transparent = b[0] & 1 ? b[3] : -1;
            } else if (label == 0xff) {
                auto id = r.take(size_t(r.u8()));
                const bool netscape = id.size() == 11 && std::memcmp(id.data(), "NETSCAPE2.0", 11) == 0;
                std::vector<uint8_t> b = r.blocks();
                if (netscape && b.size() >= 3 && b[0] == 1) {
                    const int n = b[1] | b[2] << 8;
                    st.loop = n ? n + 1 : 0;
                }
            } else {
                r.blocks();
            }
            continue;
        }
        if (kind != 0x2c) return false;
        const int left = r.u16(), top = r.u16(), w = r.u16(), h = r.u16(), local = r.u8();
        Palette pal = local & 0x80 ? readPalette(r, local) : global;
        if (transparent >= 0) {
            if (size_t(transparent) >= pal.size()) pal.resize(size_t(transparent) + 1);
            pal[size_t(transparent)] = Px{};
        }
        const int literal = r.u8();
        const std::vector<uint8_t> packed = r.blocks();
        work += int64_t(w) * h + int64_t(d.w) * d.h;
        std::vector<uint8_t> idx;
        if (!r.ok || pal.empty() || literal < 2 || literal > 8 || work > kMaxPixels ||
            !lzw(packed, literal, size_t(w) * size_t(h), idx))
            return false;
        const std::vector<uint8_t> before = disposal == 3 ? canvas : std::vector<uint8_t>();
        // Interlaced rows come in four passes.
        std::vector<int> rows;
        if (local & 0x40) {
            static constexpr std::array<std::array<int, 2>, 4> kPass = {{{0, 8}, {4, 8}, {2, 4}, {1, 2}}};
            for (const auto& [first, step] : kPass)
                for (int y = first; y < h; y += step) rows.push_back(y);
        }
        for (int row = 0; row < h; ++row) {
            const int y = top + (rows.empty() ? row : rows[size_t(row)]);
            for (int x = 0; x < w; ++x) {
                const size_t i = idx[size_t(row) * size_t(w) + size_t(x)];
                if (i >= pal.size()) return false;
                if (y >= d.h || left + x >= d.w || pal[i].a == 0) continue;
                std::memcpy(&canvas[(size_t(y) * size_t(d.w) + size_t(left + x)) * 4], &pal[i], 4);
            }
        }
        auto cell = std::make_shared<Cell>(d.w, d.h);
        cell->pixels() = canvas;
        cell->pack();
        st.cells.push_back(std::move(cell));
        st.delays.push_back(float(std::max(1.0, delay / 10.0)));
        ++st.frames;
        if (disposal == 2) {
            // Back to the background: transparent under a frame that has a transparent colour, else the file's colour.
            const Px bg = transparent < 0 && size_t(background) < global.size() ? global[size_t(background)] : Px{};
            for (int y = top; y < std::min(d.h, top + h); ++y)
                for (int x = left; x < std::min(d.w, left + w); ++x)
                    std::memcpy(&canvas[(size_t(y) * size_t(d.w) + size_t(x)) * 4], &bg, 4);
        } else if (disposal == 3) {
            canvas = before;
        } else if (disposal > 3) {
            std::fill(canvas.begin(), canvas.end(), uint8_t(0));
        }
        transparent = -1;
        disposal = delay = 0;
    }
    if (st.frames == 0) return false;
    d.states.push_back(std::move(st));
    return true;
}

}  // namespace within::vm::icon
