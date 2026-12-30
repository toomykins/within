#include "deflate.h"

#include <algorithm>
#include <array>

namespace within::vm::png {
namespace {

// Level 6.
constexpr size_t kGood = 8, kLazy = 16, kNice = 128, kChain = 128;
constexpr size_t kMinMatch = 3, kMaxMatch = 258, kWindow = 32768, kMaxDist = kWindow - kMaxMatch - kMinMatch - 1;
constexpr size_t kTooFar = 4096;         // a match of three bytes is not worth a longer distance
constexpr size_t kBlockSymbols = 16383;  // a block ends after so many
constexpr int kLitCodes = 286, kDistCodes = 30, kLenCodes = 19, kEnd = 256;

struct Code {
    uint16_t base;
    uint8_t extra;
};
constexpr std::array<Code, 29> kLength{{{3, 0},   {4, 0},   {5, 0},   {6, 0},   {7, 0},  {8, 0},  {9, 0},  {10, 0},
                                        {11, 1},  {13, 1},  {15, 1},  {17, 1},  {19, 2}, {23, 2}, {27, 2}, {31, 2},
                                        {35, 3},  {43, 3},  {51, 3},  {59, 3},  {67, 4}, {83, 4}, {99, 4}, {115, 4},
                                        {131, 5}, {163, 5}, {195, 5}, {227, 5}, {258, 0}}};
constexpr std::array<Code, 30> kDistance{{{1, 0},     {2, 0},     {3, 0},     {4, 0},      {5, 1},      {7, 1},
                                          {9, 2},     {13, 2},    {17, 3},    {25, 3},     {33, 4},     {49, 4},
                                          {65, 5},    {97, 5},    {129, 6},   {193, 6},    {257, 7},    {385, 7},
                                          {513, 8},   {769, 8},   {1025, 9},  {1537, 9},   {2049, 10},  {3073, 10},
                                          {4097, 11}, {6145, 11}, {8193, 12}, {12289, 12}, {16385, 13}, {24577, 13}}};

template <size_t N>
size_t codeOf(const std::array<Code, N>& t, size_t v) {
    return size_t(std::upper_bound(t.begin(), t.end(), v, [](size_t x, const Code& c) { return x < c.base; }) -
                  t.begin()) -
           1;
}

uint8_t litExtra(int sym) { return sym > kEnd ? kLength[size_t(sym - kEnd - 1)].extra : 0; }
int fixedLen(int sym) { return sym < 144 ? 8 : sym < 256 ? 9 : sym < 280 ? 7 : 8; }

// A Huffman code. Codes of equal cost are told apart the way zlib does it: by the order of its heap.
template <int N>
struct Tree {
    std::array<uint32_t, 2 * N + 1> freq{};
    std::array<uint8_t, 2 * N + 1> len{};
    std::array<uint16_t, N> code{};
    int last = -1;  // the last symbol that has a code

    void build(int maxLen) {
        std::array<int, 2 * N + 2> heap;
        std::array<int, 2 * N + 1> parent{};
        std::array<uint8_t, 2 * N + 1> depth{};
        int n = 0, top = 2 * N + 1;
        auto before = [&](int a, int b) { return freq[a] < freq[b] || (freq[a] == freq[b] && depth[a] <= depth[b]); };
        auto down = [&](int k) {
            const int v = heap[k];
            for (int j = k * 2; j <= n; j *= 2) {
                if (j < n && before(heap[j + 1], heap[j])) j++;
                if (before(v, heap[j])) break;
                heap[k] = heap[j], k = j;
            }
            heap[k] = v;
        };
        last = -1;
        for (int s = 0; s < N; s++) {
            len[s] = 0;
            if (freq[s]) heap[++n] = last = s;
        }
        while (n < 2) {  // a code has at least two symbols
            const int s = heap[++n] = last < 2 ? ++last : 0;
            freq[s] = 1;
        }
        for (int k = n / 2; k >= 1; k--) down(k);
        int node = N;
        do {
            const int a = heap[1];
            heap[1] = heap[n--];
            down(1);
            const int b = heap[1];
            heap[--top] = a, heap[--top] = b;
            freq[node] = freq[a] + freq[b];
            depth[node] = uint8_t(std::max(depth[a], depth[b]) + 1);
            parent[a] = parent[b] = node;
            heap[1] = node++;
            down(1);
        } while (n >= 2);
        heap[--top] = heap[1];

        std::array<int, 17> count{};
        int over = 0, h = top + 1;
        len[heap[top]] = 0;
        for (; h < 2 * N + 1; h++) {
            const int s = heap[h];
            int bits = len[parent[s]] + 1;
            if (bits > maxLen) bits = maxLen, over++;
            len[s] = uint8_t(bits);
            if (s < N) count[bits]++;
        }
        if (over) {
            for (; over > 0; over -= 2) {
                int bits = maxLen - 1;
                while (!count[bits]) bits--;
                count[bits]--, count[bits + 1] += 2, count[maxLen]--;
            }
            for (int bits = maxLen; bits; bits--)
                for (int left = count[bits]; left;)
                    if (const int s = heap[--h]; s < N) len[s] = uint8_t(bits), left--;
        }
        codes();
    }

    void codes() {
        std::array<int, 17> count{};
        std::array<uint32_t, 17> next{};
        for (int s = 0; s < N; s++) count[len[s]]++;
        count[0] = 0;
        for (size_t b = 1; b < 17; b++) next[b] = (next[b - 1] + uint32_t(count[b - 1])) << 1;
        for (int s = 0; s < N; s++) {
            uint32_t c = len[s] ? next[len[s]]++ : 0, r = 0;
            for (int i = 0; i < len[s]; i++) r |= (c >> i & 1) << (len[s] - 1 - i);
            code[s] = uint16_t(r);
        }
    }
};

struct Packer {
    std::span<const uint8_t> in;
    bool filtered;
    std::vector<uint8_t> out;

    uint64_t acc = 0;
    int fill = 0;
    std::vector<uint32_t> symbols = {};  // distance << 9 | length, or a byte
    Tree<kLitCodes> lit = {};
    Tree<kDistCodes> dist = {};
    size_t blockAt = 0;
    // The last place with a hash, and before each place the one before it. 0 is none: zlib never goes back to there.
    std::vector<uint32_t> head = std::vector<uint32_t>(32768), prev = std::vector<uint32_t>(kWindow);

    void bits(uint32_t v, int n) {
        acc |= uint64_t(v) << fill;
        for (fill += n; fill >= 8; fill -= 8, acc >>= 8) out.push_back(uint8_t(acc));
    }
    void align() {
        if (fill) bits(0, 8 - fill);
    }

    void send(const auto& litCode, const auto& litLen, const auto& distCode, const auto& distLen) {
        for (uint32_t s : symbols) {
            const size_t d = s >> 9, v = s & 511;
            if (!d) {
                bits(litCode[v], litLen[v]);
                continue;
            }
            const size_t l = codeOf(kLength, v), k = codeOf(kDistance, d);
            bits(litCode[l + kEnd + 1], litLen[l + kEnd + 1]);
            bits(uint32_t(v - kLength[l].base), kLength[l].extra);
            bits(distCode[k], distLen[k]);
            bits(uint32_t(d - kDistance[k].base), kDistance[k].extra);
        }
        bits(litCode[kEnd], litLen[kEnd]);
    }

    // The code lengths of a tree, runs shortened: a symbol, and how many more there are with its extra bits.
    struct Run {
        uint8_t sym, more, extra;
    };
    static void runs(const auto& t, std::vector<Run>& to) {
        int before = -1;
        for (int s = 0; s <= t.last;) {
            const int l = t.len[size_t(s)], most = !l ? 138 : l == before ? 6 : 7;
            int n = 1;
            while (n < most && s + n <= t.last && t.len[size_t(s + n)] == l) n++;
            s += n;
            if (!l && n >= 3) {
                to.push_back(n <= 10 ? Run{17, uint8_t(n - 3), 3} : Run{18, uint8_t(n - 11), 7});
            } else if (l && n >= (l == before ? 3 : 4)) {
                if (l != before) to.push_back({uint8_t(l), 0, 0}), n--;
                to.push_back({16, uint8_t(n - 3), 2});
            } else {
                to.insert(to.end(), size_t(n), Run{uint8_t(l), 0, 0});
            }
            before = l;
        }
    }

    void block(size_t end, bool isLast) {
        static constexpr uint8_t order[kLenCodes] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        lit.freq[kEnd] = 1;
        std::array<uint32_t, kLitCodes> lf;
        std::array<uint32_t, kDistCodes> df;
        std::copy_n(lit.freq.begin(), kLitCodes, lf.begin());
        std::copy_n(dist.freq.begin(), kDistCodes, df.begin());
        lit.build(15);
        dist.build(15);
        std::vector<Run> lens;
        runs(lit, lens);
        runs(dist, lens);
        Tree<kLenCodes> lt;
        for (const Run& r : lens) lt.freq[r.sym]++;
        lt.build(7);
        int shown = kLenCodes;
        while (shown > 4 && !lt.len[order[shown - 1]]) shown--;

        size_t own = 14 + 3 * size_t(shown), fixed = 0;
        for (const Run& r : lens) own += size_t(lt.len[r.sym]) + r.extra;
        for (int s = 0; s < kLitCodes; s++) {
            own += size_t(lf[size_t(s)]) * size_t(lit.len[size_t(s)] + litExtra(s));
            fixed += size_t(lf[size_t(s)]) * size_t(fixedLen(s) + litExtra(s));
        }
        for (size_t s = 0; s < kDistCodes; s++) {
            own += size_t(df[s]) * size_t(dist.len[s] + kDistance[s].extra);
            fixed += size_t(df[s]) * size_t(5 + kDistance[s].extra);
        }
        const size_t ownBytes = (own + 10) / 8, fixedBytes = (fixed + 10) / 8, raw = end - blockAt;
        bits(isLast, 1);
        if (raw + 4 <= std::min(ownBytes, fixedBytes) && raw <= 0xffff) {
            bits(0, 2);
            align();
            bits(uint32_t(raw), 16);
            bits(~uint32_t(raw) & 0xffff, 16);
            out.insert(out.end(), in.begin() + long(blockAt), in.begin() + long(end));
        } else if (fixedBytes <= ownBytes) {
            static const auto fixedLit = [] {
                Tree<288> t;
                for (int s = 0; s < 288; s++) t.len[size_t(s)] = uint8_t(fixedLen(s));
                t.codes();
                return t;
            }();
            static const auto fixedDist = [] {
                Tree<kDistCodes> t;
                for (size_t s = 0; s < kDistCodes; s++) t.len[s] = 5;
                t.codes();
                return t;
            }();
            bits(1, 2);
            send(fixedLit.code, fixedLit.len, fixedDist.code, fixedDist.len);
        } else {
            bits(2, 2);
            bits(uint32_t(lit.last + 1 - 257), 5);
            bits(uint32_t(dist.last), 5);
            bits(uint32_t(shown - 4), 4);
            for (int k = 0; k < shown; k++) bits(lt.len[order[k]], 3);
            for (const Run& r : lens) {
                bits(lt.code[r.sym], lt.len[r.sym]);
                bits(r.more, r.extra);
            }
            send(lit.code, lit.len, dist.code, dist.len);
        }
        if (isLast) align();
        blockAt = end;
        symbols.clear();
        lit.freq.fill(0);
        dist.freq.fill(0);
    }

    bool byte(uint8_t c) {
        symbols.push_back(c);
        lit.freq[c]++;
        return symbols.size() == kBlockSymbols;
    }
    bool match(size_t len, size_t d) {
        symbols.push_back(uint32_t(d << 9 | len));
        lit.freq[codeOf(kLength, len) + kEnd + 1]++;
        dist.freq[codeOf(kDistance, d)]++;
        return symbols.size() == kBlockSymbols;
    }

    size_t insert(size_t at) {
        uint32_t& h = head[(uint32_t(in[at]) << 10 ^ uint32_t(in[at + 1]) << 5 ^ in[at + 2]) & 32767];
        const size_t was = h;
        prev[at % kWindow] = h;
        h = uint32_t(at);
        return was;
    }

    // The longest match longer than `best`, going back from `cur`; `from` is where it is.
    size_t longest(size_t at, size_t cur, size_t best, size_t& from) const {
        const uint8_t* const p = in.data();
        const size_t left = in.size() - at, most = std::min(left, kMaxMatch), nice = std::min(left, kNice);
        const size_t limit = at > kMaxDist ? at - kMaxDist : 0;
        for (size_t chain = best >= kGood ? kChain / 4 : kChain; chain; chain--) {
            if (best < most && p[cur + best] == p[at + best] && p[cur] == p[at] && p[cur + 1] == p[at + 1]) {
                size_t n = 2;
                while (n < most && p[cur + n] == p[at + n]) n++;
                if (n > best) {
                    best = n, from = cur;
                    if (n >= nice) break;
                }
            }
            cur = prev[cur % kWindow];
            if (cur <= limit) break;
        }
        return best;
    }

    // Each match waits for the one a byte later, and gives way to a longer one.
    void run() {
        const size_t n = in.size();
        size_t len = 2, from = 0;
        bool held = false;  // the byte before `at` has not been sent
        for (size_t at = 0; at < n;) {
            const size_t cur = at + kMinMatch <= n ? insert(at) : 0;
            const size_t lastLen = len, lastFrom = from;
            len = 2;
            if (cur && lastLen < kLazy && at - cur <= kMaxDist) {
                len = std::min(longest(at, cur, lastLen, from), n - at);
                if (len <= 5 && (filtered || (len == kMinMatch && at - from > kTooFar))) len = 2;
            }
            if (lastLen >= kMinMatch && len <= lastLen) {
                const bool full = match(lastLen, at - 1 - lastFrom);
                const size_t end = at - 1 + lastLen;
                for (at++; at < end; at++)
                    if (at + kMinMatch <= n) insert(at);
                held = false;
                len = 2;
                if (full) block(at, false);
            } else {
                if (held && byte(in[at - 1])) block(at, false);
                held = true;
                at++;
            }
        }
        if (held) byte(in[n - 1]);
        block(n, true);
    }
};

}  // namespace

std::vector<uint8_t> zlibPack(std::span<const uint8_t> in, bool filtered) {
    Packer p{in, filtered, {0x78, 0x9c}};
    p.run();
    uint32_t a = 1, b = 0;
    for (size_t at = 0; at < in.size();) {
        for (const size_t end = std::min(in.size(), at + 5552); at < end; at++) a += in[at], b += a;
        a %= 65521, b %= 65521;
    }
    for (uint32_t v : {b, a}) p.out.push_back(uint8_t(v >> 8)), p.out.push_back(uint8_t(v));
    return std::move(p.out);
}

}  // namespace within::vm::png
