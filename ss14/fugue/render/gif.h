#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "render/image.h"

namespace fugue::assets {

// false + why on any malformed stream (a bad later frame rejects the whole file).
bool decodeGifFirstFrame(const uint8_t* d, size_t n, RgbaImage& out, std::string& why);

struct GifAnimation {
    int w = 0, h = 0;  // the logical screen = one frame
    int frames = 0;
    RgbaImage strip;  // w x (h*frames): frame i, already composited, at rows [i*h, (i+1)*h)
    std::vector<double> delays;
    int64_t loop = 0;
};

// false + why on a malformed stream, or when the composited frames would exceed maxBytes.
bool decodeGifAnimation(const uint8_t* d, size_t n, GifAnimation& out, std::string& why, size_t maxBytes);

}  // namespace fugue::assets
