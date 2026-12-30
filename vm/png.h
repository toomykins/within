// A dependency-free inflate, zlib wrapper, PNG decoder and PNG encoder, enough for .dmi sheets.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace within::vm::png {

// Inflates a raw deflate stream. `limit` bounds the output (a decompression bomb returns false).
bool inflate(std::span<const uint8_t> in, std::vector<uint8_t>& out, size_t limit = size_t(1) << 28);
// Inflates a zlib stream (2-byte header, deflate, Adler-32 not verified).
bool zlibInflate(std::span<const uint8_t> in, std::vector<uint8_t>& out, size_t limit = size_t(1) << 28);

struct Image {
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> rgba;  // top-down rows, straight (non-premultiplied) alpha
};

// Decodes a PNG of any colour type and bit depth, interlaced or not. False on a malformed file.
bool decode(std::span<const uint8_t> data, Image& out);

// A PNG chunk's body by type: the first match. `from` continues after an earlier match.
struct Chunk {
    std::string type;
    std::span<const uint8_t> body;
};
bool chunks(std::span<const uint8_t> data, std::vector<Chunk>& out);

std::vector<uint8_t> encode(const Image& im, std::string_view text = {});

uint32_t crc32(std::span<const uint8_t> b, uint32_t crc = 0);

}  // namespace within::vm::png
