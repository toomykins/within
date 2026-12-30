#include "png.h"

#include <array>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

#include "deflate.h"

namespace within::vm::png {

namespace {

struct Bits {
    std::span<const uint8_t> in;
    size_t pos = 0;
    uint32_t buf = 0;
    int cnt = 0;
    bool eof = false;

    uint32_t get(int n) {
        while (cnt < n) {
            if (pos >= in.size()) {
                eof = true;
                return 0;
            }
            buf |= uint32_t(in[pos++]) << cnt;
            cnt += 8;
        }
        uint32_t v = buf & ((1u << n) - 1);
        buf >>= n;
        cnt -= n;
        return v;
    }
};

struct Huff {
    std::array<uint16_t, 16> count{};
    std::array<uint16_t, 288> symbol{};

    bool build(const uint8_t* len, int n) {
        count.fill(0);
        for (int i = 0; i < n; ++i) ++count[len[i]];
        if (count[0] == n) return true;
        int left = 1;
        for (int l = 1; l < 16; ++l) {
            left <<= 1;
            left -= count[l];
            if (left < 0) return false;
        }
        std::array<uint16_t, 16> offs{};
        for (int l = 1; l < 15; ++l) offs[l + 1] = uint16_t(offs[l] + count[l]);
        for (int i = 0; i < n; ++i)
            if (len[i]) symbol[offs[len[i]]++] = uint16_t(i);
        return true;
    }

    int decode(Bits& b) const {
        int code = 0, first = 0, index = 0;
        for (int l = 1; l < 16; ++l) {
            code |= int(b.get(1));
            if (b.eof) return -1;
            int c = count[l];
            if (code - c < first) return symbol[index + (code - first)];
            index += c;
            first += c;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }
};

constexpr uint16_t kLenBase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                   31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr uint16_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                    2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr uint16_t kDistBase[30] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                    33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                    1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr uint16_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                     6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

bool codes(Bits& b, std::vector<uint8_t>& out, const Huff& lit, const Huff& dist, size_t limit) {
    for (;;) {
        int sym = lit.decode(b);
        if (sym < 0) return false;
        if (sym < 256) {
            if (out.size() >= limit) return false;
            out.push_back(uint8_t(sym));
        } else if (sym == 256) {
            return true;
        } else {
            sym -= 257;
            if (sym >= 29) return false;
            size_t len = kLenBase[sym] + b.get(kLenExtra[sym]);
            int ds = dist.decode(b);
            if (ds < 0 || ds >= 30) return false;
            size_t d = kDistBase[ds] + b.get(kDistExtra[ds]);
            if (b.eof || d > out.size() || out.size() + len > limit) return false;
            size_t from = out.size() - d;
            for (size_t i = 0; i < len; ++i) out.push_back(out[from + i]);
        }
    }
}

uint32_t be32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

uint32_t crcTable(int n) {
    uint32_t c = uint32_t(n);
    for (int k = 0; k < 8; ++k) c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
    return c;
}

}  // namespace

bool inflate(std::span<const uint8_t> in, std::vector<uint8_t>& out, size_t limit) {
    Bits b{in};
    int last;
    do {
        last = int(b.get(1));
        int type = int(b.get(2));
        if (b.eof) return false;
        if (type == 0) {
            b.buf = 0;
            b.cnt = 0;
            if (b.pos + 4 > in.size()) return false;
            uint32_t len = in[b.pos] | uint32_t(in[b.pos + 1]) << 8;
            uint32_t nlen = in[b.pos + 2] | uint32_t(in[b.pos + 3]) << 8;
            b.pos += 4;
            if ((len ^ 0xffff) != nlen || b.pos + len > in.size() || out.size() + len > limit) return false;
            out.insert(out.end(), in.begin() + long(b.pos), in.begin() + long(b.pos + len));
            b.pos += len;
        } else if (type == 1) {
            uint8_t l[288];
            int i = 0;
            for (; i < 144; ++i) l[i] = 8;
            for (; i < 256; ++i) l[i] = 9;
            for (; i < 280; ++i) l[i] = 7;
            for (; i < 288; ++i) l[i] = 8;
            Huff lit, dist;
            lit.build(l, 288);
            uint8_t d[30];
            std::memset(d, 5, sizeof d);
            dist.build(d, 30);
            if (!codes(b, out, lit, dist, limit)) return false;
        } else if (type == 2) {
            int nlen = int(b.get(5)) + 257, ndist = int(b.get(5)) + 1, ncode = int(b.get(4)) + 4;
            if (b.eof || nlen > 286 || ndist > 30) return false;
            static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            uint8_t lens[320] = {};
            for (int i = 0; i < ncode; ++i) lens[order[i]] = uint8_t(b.get(3));
            Huff cl;
            if (!cl.build(lens, 19)) return false;
            // build() accepts an incomplete set only when empty; a complete code is required here
            int idx = 0;
            uint8_t ll[320] = {};
            while (idx < nlen + ndist) {
                int sym = cl.decode(b);
                if (sym < 0) return false;
                if (sym < 16) {
                    ll[idx++] = uint8_t(sym);
                } else {
                    int rep, val = 0;
                    if (sym == 16) {
                        if (idx == 0) return false;
                        val = ll[idx - 1];
                        rep = 3 + int(b.get(2));
                    } else if (sym == 17) {
                        rep = 3 + int(b.get(3));
                    } else {
                        rep = 11 + int(b.get(7));
                    }
                    if (idx + rep > nlen + ndist) return false;
                    while (rep--) ll[idx++] = uint8_t(val);
                }
            }
            Huff lit, dist;
            if (!lit.build(ll, nlen) || !dist.build(ll + nlen, ndist)) return false;
            if (!codes(b, out, lit, dist, limit)) return false;
        } else {
            return false;
        }
    } while (!last);
    return true;
}

bool zlibInflate(std::span<const uint8_t> in, std::vector<uint8_t>& out, size_t limit) {
    if (in.size() < 2 || (in[0] & 0x0f) != 8 || ((in[0] << 8 | in[1]) % 31) != 0) return false;
    size_t skip = (in[1] & 0x20) ? 6 : 2;
    if (in.size() < skip) return false;
    return inflate(in.subspan(skip), out, limit);
}

uint32_t crc32(std::span<const uint8_t> b, uint32_t crc) {
    static const std::array<uint32_t, 256> table = [] {
        std::array<uint32_t, 256> t{};
        for (int i = 0; i < 256; ++i) t[size_t(i)] = crcTable(i);
        return t;
    }();
    crc = ~crc;
    for (uint8_t c : b) crc = table[(crc ^ c) & 0xff] ^ (crc >> 8);
    return ~crc;
}

bool chunks(std::span<const uint8_t> data, std::vector<Chunk>& out) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (data.size() < 8 || std::memcmp(data.data(), sig, 8) != 0) return false;
    size_t p = 8;
    while (p + 12 <= data.size()) {
        size_t len = be32(&data[p]);
        if (p + 12 + len > data.size()) return false;
        out.push_back({std::string(reinterpret_cast<const char*>(&data[p + 4]), 4), data.subspan(p + 8, len)});
        p += 12 + len;
        if (out.back().type == "IEND") break;
    }
    return true;
}

namespace {

int paeth(int a, int b, int c) {
    int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    return pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
}

// Unfilters one pass of `rows` rows of `rowBytes` bytes from `data` at `pos`; false when short.
bool unfilter(const std::vector<uint8_t>& data, size_t& pos, size_t rows, size_t rowBytes, size_t bpp,
              std::vector<uint8_t>& out) {
    out.assign(rows * rowBytes, 0);
    for (size_t y = 0; y < rows; ++y) {
        if (pos + 1 + rowBytes > data.size()) return false;
        int ft = data[pos++];
        uint8_t* cur = &out[y * rowBytes];
        const uint8_t* up = y ? &out[(y - 1) * rowBytes] : nullptr;
        std::memcpy(cur, &data[pos], rowBytes);
        pos += rowBytes;
        for (size_t i = 0; i < rowBytes; ++i) {
            int a = i >= bpp ? cur[i - bpp] : 0, b = up ? up[i] : 0, c = (up && i >= bpp) ? up[i - bpp] : 0;
            switch (ft) {
                case 0: break;
                case 1: cur[i] = uint8_t(cur[i] + a); break;
                case 2: cur[i] = uint8_t(cur[i] + b); break;
                case 3: cur[i] = uint8_t(cur[i] + ((a + b) >> 1)); break;
                case 4: cur[i] = uint8_t(cur[i] + paeth(a, b, c)); break;
                default: return false;
            }
        }
    }
    return true;
}

}  // namespace

bool decode(std::span<const uint8_t> data, Image& out) {
    std::vector<Chunk> cs;
    if (!chunks(data, cs)) return false;
    uint32_t w = 0, h = 0;
    int depth = 0, ctype = 0, interlace = 0;
    std::vector<uint8_t> idat, plte, trns;
    bool haveHdr = false;
    for (const Chunk& c : cs) {
        if (c.type == "IHDR" && c.body.size() >= 13) {
            w = be32(&c.body[0]);
            h = be32(&c.body[4]);
            depth = c.body[8];
            ctype = c.body[9];
            interlace = c.body[12];
            haveHdr = true;
        } else if (c.type == "PLTE") {
            plte.assign(c.body.begin(), c.body.end());
        } else if (c.type == "tRNS") {
            trns.assign(c.body.begin(), c.body.end());
        } else if (c.type == "IDAT") {
            idat.insert(idat.end(), c.body.begin(), c.body.end());
        }
    }
    if (!haveHdr || w == 0 || h == 0 || w > 32768 || h > 32768) return false;
    int channels;
    switch (ctype) {
        case 0: channels = 1; break;
        case 2: channels = 3; break;
        case 3: channels = 1; break;
        case 4: channels = 2; break;
        case 6: channels = 4; break;
        default: return false;
    }
    if (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16) return false;
    if (ctype == 3 && (depth == 16 || plte.empty())) return false;
    std::vector<uint8_t> raw;
    size_t cap = size_t(w) * h * size_t(channels) * 2 + size_t(h) * 8 + 4096;
    if (!zlibInflate(idat, raw, cap + (cap >> 3))) return false;

    const size_t bitsPerPx = size_t(channels) * size_t(depth);
    const size_t bpp = std::max<size_t>(1, bitsPerPx / 8);
    out.w = w;
    out.h = h;
    out.rgba.assign(size_t(w) * h * 4, 0);

    auto sample = [&](const uint8_t* row, size_t x, int ch) -> uint32_t {
        size_t bit = (x * size_t(channels) + size_t(ch)) * size_t(depth);
        if (depth == 8) return row[bit / 8];
        if (depth == 16) return uint32_t(row[bit / 8]) << 8 | row[bit / 8 + 1];
        int shift = 8 - depth - int(bit % 8);
        return (row[bit / 8] >> shift) & ((1u << depth) - 1);
    };
    auto to8 = [&](uint32_t v) -> uint8_t {
        if (depth == 8) return uint8_t(v);
        if (depth == 16) return uint8_t(v >> 8);
        return uint8_t(v * 255 / ((1u << depth) - 1));
    };
    auto put = [&](size_t x, size_t y, const uint8_t* row, size_t rx) {
        uint8_t* px = &out.rgba[(y * w + x) * 4];
        switch (ctype) {
            case 0: {
                uint32_t g = sample(row, rx, 0);
                uint8_t v = to8(g);
                uint8_t a = 255;
                if (trns.size() >= 2 && g == (uint32_t(trns[0]) << 8 | trns[1])) a = 0;
                px[0] = px[1] = px[2] = v;
                px[3] = a;
                break;
            }
            case 2: {
                uint32_t r = sample(row, rx, 0), g = sample(row, rx, 1), b = sample(row, rx, 2);
                px[0] = to8(r);
                px[1] = to8(g);
                px[2] = to8(b);
                px[3] = 255;
                if (trns.size() >= 6 && r == (uint32_t(trns[0]) << 8 | trns[1]) &&
                    g == (uint32_t(trns[2]) << 8 | trns[3]) && b == (uint32_t(trns[4]) << 8 | trns[5]))
                    px[3] = 0;
                break;
            }
            case 3: {
                uint32_t i = sample(row, rx, 0);
                if (i * 3 + 2 < plte.size()) {
                    px[0] = plte[i * 3];
                    px[1] = plte[i * 3 + 1];
                    px[2] = plte[i * 3 + 2];
                }
                px[3] = i < trns.size() ? trns[i] : 255;
                break;
            }
            case 4:
                px[0] = px[1] = px[2] = to8(sample(row, rx, 0));
                px[3] = to8(sample(row, rx, 1));
                break;
            default:
                px[0] = to8(sample(row, rx, 0));
                px[1] = to8(sample(row, rx, 1));
                px[2] = to8(sample(row, rx, 2));
                px[3] = to8(sample(row, rx, 3));
        }
    };

    size_t pos = 0;
    std::vector<uint8_t> pass;
    if (!interlace) {
        size_t rowBytes = (size_t(w) * bitsPerPx + 7) / 8;
        if (!unfilter(raw, pos, h, rowBytes, bpp, pass)) return false;
        for (size_t y = 0; y < h; ++y)
            for (size_t x = 0; x < w; ++x) put(x, y, &pass[y * rowBytes], x);
        return true;
    }
    static const int x0[7] = {0, 4, 0, 2, 0, 1, 0}, y0[7] = {0, 0, 4, 0, 2, 0, 1};
    static const int dx[7] = {8, 8, 4, 4, 2, 2, 1}, dy[7] = {8, 8, 8, 4, 4, 2, 2};
    for (int p = 0; p < 7; ++p) {
        size_t pw = (w + size_t(dx[p]) - 1 - size_t(x0[p])) / size_t(dx[p]);
        size_t ph = (h + size_t(dy[p]) - 1 - size_t(y0[p])) / size_t(dy[p]);
        if (w <= size_t(x0[p]) || h <= size_t(y0[p])) continue;
        size_t rowBytes = (pw * bitsPerPx + 7) / 8;
        if (!unfilter(raw, pos, ph, rowBytes, bpp, pass)) return false;
        for (size_t y = 0; y < ph; ++y)
            for (size_t x = 0; x < pw; ++x)
                put(size_t(x0[p]) + x * size_t(dx[p]), size_t(y0[p]) + y * size_t(dy[p]), &pass[y * rowBytes], x);
    }
    return true;
}

namespace {

// The rows of an RGBA picture, each behind the filter that leaves the smallest sum of its bytes taken as signed.
std::vector<uint8_t> filteredRows(const Image& im) {
    const size_t n = size_t(im.w) * 4;
    std::vector<uint8_t> raw, zero(n), tried[5];
    raw.reserve((n + 1) * im.h);
    for (auto& t : tried) t.resize(n);
    const uint8_t* up = zero.data();
    for (uint32_t y = 0; y < im.h; ++y) {
        const uint8_t* const r = im.rgba.data() + y * n;
        for (size_t i = 0; i < n; ++i) {
            const int a = i < 4 ? 0 : r[i - 4], b = up[i], c = i < 4 ? 0 : up[i - 4];
            const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
            tried[0][i] = r[i];
            tried[1][i] = uint8_t(r[i] - a);
            tried[2][i] = uint8_t(r[i] - b);
            tried[3][i] = uint8_t(r[i] - ((a + b) >> 1));
            tried[4][i] = uint8_t(r[i] - (pa <= pb && pa <= pc ? a : pb <= pc ? b : c));
        }
        size_t best = 0, least = ~size_t(0);
        for (size_t f = 0; f < 5; ++f) {
            size_t sum = 0;
            for (uint8_t v : tried[f]) sum += size_t(v < 128 ? v : 256 - v);
            if (sum < least) best = f, least = sum;
        }
        raw.push_back(uint8_t(best));
        raw.insert(raw.end(), tried[best].begin(), tried[best].end());
        up = r;
    }
    return raw;
}

// The picture as at most 256 colours, when it has no more and none is half seen through: the colours in the order they
// come, the first invisible one changed over with colour 0. Every other invisible one leaves an unused copy of it.
bool palette(const Image& im, std::vector<uint8_t>& colours, bool& invisible, std::vector<uint8_t>& index) {
    std::unordered_map<uint32_t, uint8_t> at;
    std::vector<uint32_t> seen;
    index.resize(im.rgba.size() / 4);
    size_t clear = 256;
    uint32_t before = 0;
    for (size_t i = 0; i < index.size(); ++i) {
        const uint8_t* p = &im.rgba[i * 4];
        const uint32_t v = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
        if (i && v == before) {
            index[i] = index[i - 1];
            continue;
        }
        before = v;
        if (p[3] != 0 && p[3] != 255) return false;
        auto [it, fresh] = at.try_emplace(v, uint8_t(seen.size()));
        if (fresh) {
            if (seen.size() == 256) return false;
            if (!p[3] && clear == 256) clear = seen.size();
            seen.push_back(!p[3] ? seen.empty() || clear == seen.size() ? v : seen[clear] : v);
            if (!p[3]) it->second = uint8_t(clear);
        }
        index[i] = it->second;
    }
    invisible = clear < 256;
    if (invisible && clear) {
        std::swap(seen[0], seen[clear]);
        for (uint8_t& v : index) v = v == clear ? 0 : v == 0 ? uint8_t(clear) : v;
    }
    for (uint32_t v : seen)
        for (int k = 24; k > 0; k -= 8) colours.push_back(uint8_t(v >> k));
    return true;
}

}  // namespace

std::vector<uint8_t> encode(const Image& im, std::string_view text) {
    std::vector<uint8_t> o = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    auto put32 = [](std::vector<uint8_t>& v, uint32_t x) {
        for (int k = 24; k >= 0; k -= 8) v.push_back(uint8_t(x >> k));
    };
    auto chunk = [&](std::string_view t, std::span<const uint8_t> body) {
        put32(o, uint32_t(body.size()));
        size_t at = o.size();
        o.insert(o.end(), t.begin(), t.end());
        o.insert(o.end(), body.begin(), body.end());
        put32(o, crc32(std::span<const uint8_t>(o.data() + at, o.size() - at)));
    };
    std::vector<uint8_t> colours, index, raw;
    bool invisible = false;
    const bool few = palette(im, colours, invisible, index);
    const size_t n = colours.size() / 3;
    const uint8_t depth = !few || n > 16 - 1 ? 8 : n <= 2 ? 1 : n <= 4 ? 2 : 4;
    if (few) {
        const size_t bytes = (size_t(im.w) * depth + 7) / 8;
        raw.assign((bytes + 1) * im.h, 0);
        for (size_t y = 0; y < im.h; ++y)
            for (size_t x = 0; x < im.w; ++x)
                raw[y * (bytes + 1) + 1 + x * depth / 8] |= uint8_t(index[y * im.w + x] << (8 - depth - x * depth % 8));
    } else {
        raw = filteredRows(im);
    }

    std::vector<uint8_t> hdr;
    put32(hdr, im.w);
    put32(hdr, im.h);
    hdr.insert(hdr.end(), {depth, uint8_t(few ? 3 : 6), 0, 0, 0});
    chunk("IHDR", hdr);
    if (few) chunk("PLTE", colours);
    if (few && invisible) chunk("tRNS", std::vector<uint8_t>{0});
    if (!text.empty()) {
        static constexpr std::string_view key("Description\0\0", 13);
        std::vector<uint8_t> body(key.begin(), key.end());
        const auto z = zlibPack({reinterpret_cast<const uint8_t*>(text.data()), text.size()}, !few);
        body.insert(body.end(), z.begin(), z.end());
        chunk("zTXt", body);
    }
    std::vector<uint8_t> z = zlibPack(raw, !few);
    // The header names the smallest window that holds the picture.
    int window = 7;
    while (window > 0 && raw.size() <= size_t(128) << window) --window;
    z[0] = uint8_t(window << 4 | 8);
    z[1] = 0x80;
    z[1] = uint8_t(0x80 + 31 - (z[0] * 256 + 0x80) % 31);
    for (size_t at = 0; at < z.size(); at += 8192)
        chunk("IDAT", std::span<const uint8_t>(z).subspan(at, std::min<size_t>(8192, z.size() - at)));
    chunk("IEND", {});
    return o;
}

}  // namespace within::vm::png
