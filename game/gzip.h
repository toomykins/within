// A streaming gzip writer (RFC 1951, RFC 1952): greedy matches within a block, the fixed codes, and a stored block where
// those would be longer, as they are for the enciphered files most of a world is made of.
#pragma once
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace within::game {

class GzipWriter {
public:
    using Sink = std::function<bool(const uint8_t*, size_t)>;  // false: the bytes could not be written
    explicit GzipWriter(Sink sink);
    bool write(const uint8_t* p, size_t n);
    bool finish();
    uint64_t in() const { return in_; }
    uint64_t out() const { return out_; }

private:
    bool block(bool last);
    void bits(uint32_t v, int n);
    void alignByte();
    void literal(uint8_t c);
    void match(size_t len, size_t dist);
    bool flush();

    Sink sink_;
    std::vector<uint8_t> held_, bytes_;
    std::vector<uint32_t> steps_;  // of the block: a literal, or 1<<31 | distance - 1 << 9 | length
    std::vector<uint16_t> last_;   // hash of 4 bytes -> where they were last, plus one
    uint64_t in_ = 0, out_ = 0, acc_ = 0;
    int fill_ = 0;
    uint32_t crc_ = 0;
};

}  // namespace within::game
