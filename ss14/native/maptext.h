// How much room a maptext takes as OpenDream's client draws it.
#pragma once
#include <cstdint>
#include <string>
#include <utility>

namespace bridge {
// The width and height in pixels of this HTML, wrapped at that width; 0 = not wrapped.
std::pair<int, int> textSize(const std::string& html, int width);
}  // namespace bridge
