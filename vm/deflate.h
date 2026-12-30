#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace within::vm::png {

// `filtered` is zlib's Z_FILTERED strategy, for picture rows that went through a filter.
std::vector<uint8_t> zlibPack(std::span<const uint8_t> in, bool filtered);

}  // namespace within::vm::png
