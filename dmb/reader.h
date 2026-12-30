#pragma once
// A forward reader over the image. Past the end it reads zeros and fails for good, so a caller may check once per
// record.
#include <cstdint>
#include <cstring>
#include <span>

namespace within::dmb {

class Reader {
public:
    Reader(std::span<const uint8_t> b, int64_t pos, bool wide) : b_(b), pos_(pos), wide_(wide) {}

    uint8_t u8() { return take(1) ? b_[size_t(pos_ - 1)] : 0; }
    uint16_t u16() {
        if (!take(2)) return 0;
        const uint8_t* p = &b_[size_t(pos_ - 2)];
        return uint16_t(p[0] | p[1] << 8);
    }
    uint32_t u32() {
        if (!take(4)) return 0;
        const uint8_t* p = &b_[size_t(pos_ - 4)];
        return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    }
    float f32() {
        const uint32_t v = u32();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    // An index into another table, or a table's length: a word of the container's width. 0xffff is "none" in both.
    uint32_t ref() { return wide_ ? u32() : u16(); }
    // A table's length; one whose records, of at least minSize bytes each, cannot fit in the file fails the reader.
    uint32_t count(int64_t minSize) { return fits(ref(), minSize); }
    uint32_t fits(uint32_t n, int64_t minSize) {
        if (int64_t(n) * minSize <= left()) return n;
        ok_ = false;
        return 0;
    }
    void skip(int64_t n) { take(n); }

    bool ok() const { return ok_; }
    int pos() const { return int(pos_); }
    int refSize() const { return wide_ ? 4 : 2; }

private:
    int64_t left() const { return int64_t(b_.size()) - pos_; }
    bool take(int64_t n) {
        if (!ok_ || n > left()) return ok_ = false;
        pos_ += n;
        return true;
    }

    std::span<const uint8_t> b_;
    int64_t pos_;
    bool wide_, ok_ = true;
};

}  // namespace within::dmb
