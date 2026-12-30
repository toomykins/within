#include "gzip.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "../vm/png.h"

namespace within::game {

namespace {

constexpr size_t kBlock = 0xffff;  // what one stored block can hold
constexpr size_t kMinMatch = 4, kMaxMatch = 258, kMaxDist = 32768;
constexpr int kHashBits = 14;
constexpr uint32_t kIsMatch = 1u << 31;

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

uint32_t reversed(uint32_t v, int n) {
    uint32_t r = 0;
    for (int i = 0; i < n; i++) r |= (v >> i & 1) << (n - 1 - i);
    return r;
}

uint32_t load32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

}  // namespace

GzipWriter::GzipWriter(Sink sink) : sink_(std::move(sink)), last_(size_t(1) << kHashBits) {
    held_.reserve(kBlock);
    bytes_ = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 3};
}

void GzipWriter::bits(uint32_t v, int n) {
    acc_ |= uint64_t(v) << fill_;
    for (fill_ += n; fill_ >= 8; fill_ -= 8, acc_ >>= 8) bytes_.push_back(uint8_t(acc_));
}

void GzipWriter::alignByte() {
    if (fill_) bits(0, 8 - fill_);
}

void GzipWriter::literal(uint8_t c) {
    if (c < 144)
        bits(reversed(0x30u + c, 8), 8);
    else
        bits(reversed(0x190u + c - 144, 9), 9);
}

void GzipWriter::match(size_t len, size_t dist) {
    const size_t l = codeOf(kLength, len), d = codeOf(kDistance, dist);
    if (l + 1 < 24)
        bits(reversed(uint32_t(l + 1), 7), 7);
    else
        bits(reversed(uint32_t(0xc0 + l + 1 - 24), 8), 8);
    bits(uint32_t(len - kLength[l].base), kLength[l].extra);
    bits(reversed(uint32_t(d), 5), 5);
    bits(uint32_t(dist - kDistance[d].base), kDistance[d].extra);
}

bool GzipWriter::flush() {
    out_ += bytes_.size();
    const bool ok = bytes_.empty() || sink_(bytes_.data(), bytes_.size());
    bytes_.clear();
    return ok;
}

bool GzipWriter::block(bool last) {
    const uint8_t* p = held_.data();
    const size_t n = held_.size();
    steps_.clear();
    std::fill(last_.begin(), last_.end(), uint16_t(0));
    size_t cost = 0, misses = 0;
    for (size_t i = 0; i < n;) {
        if (i + kMinMatch <= n) {
            uint16_t& at = last_[load32(p + i) * 2654435761u >> (32 - kHashBits)];
            const size_t from = at;
            at = uint16_t(i + 1);
            if (from && i - (from - 1) <= kMaxDist && load32(p + from - 1) == load32(p + i)) {
                const size_t dist = i - (from - 1), most = std::min(n - i, kMaxMatch);
                size_t len = kMinMatch;
                while (len < most && p[i + len] == p[i + len - dist]) len++;
                const size_t l = codeOf(kLength, len);
                cost += (l + 1 < 24 ? 7u : 8u) + kLength[l].extra + 5u + kDistance[codeOf(kDistance, dist)].extra;
                steps_.push_back(kIsMatch | uint32_t(dist - 1) << 9 | uint32_t(len));
                i += len;
                misses = 0;
                continue;
            }
        }
        // The longer nothing repeats, the fewer places are looked at.
        for (size_t stop = std::min(n, i + 1 + (misses++ >> 5)); i < stop; i++) {
            steps_.push_back(p[i]);
            cost += p[i] < 144 ? 8 : 9;
        }
    }
    bits(last, 1);
    if (cost < n * 8 + 32) {
        bits(1, 2);
        for (uint32_t s : steps_) {
            if (s & kIsMatch)
                match(s & 0x1ff, (s >> 9 & 0x7fff) + 1);
            else
                literal(uint8_t(s));
        }
        bits(0, 7);
    } else {
        bits(0, 2);
        alignByte();
        for (uint32_t v : {uint32_t(n), ~uint32_t(n)}) bits(v & 0xffff, 16);
        bytes_.insert(bytes_.end(), held_.begin(), held_.end());
    }
    held_.clear();
    return flush();
}

bool GzipWriter::write(const uint8_t* p, size_t n) {
    crc_ = vm::png::crc32({p, n}, crc_);
    in_ += n;
    while (n) {
        const size_t take = std::min(n, kBlock - held_.size());
        held_.insert(held_.end(), p, p + take);
        p += take, n -= take;
        if (held_.size() == kBlock && !block(false)) return false;
    }
    return true;
}

bool GzipWriter::finish() {
    if (!block(true)) return false;
    alignByte();
    for (uint32_t v : {crc_, uint32_t(in_)})
        for (int i = 0; i < 4; i++) bytes_.push_back(uint8_t(v >> (8 * i)));
    return flush();
}

}  // namespace within::game
