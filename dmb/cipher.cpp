// The positional cipher of the string table: the key is the offset from the first header line, +9 per character.
#include "internal.h"

namespace within::dmb {
std::string decryptRecord(std::span<const uint8_t> data, int off, int n, int base) {
    std::string out(static_cast<size_t>(n), '\0');
    uint8_t k = uint8_t(off - base);
    for (int i = 0; i < n; i++) {
        out[static_cast<size_t>(i)] = char(data[static_cast<size_t>(off + i)] ^ k);
        k = uint8_t(k + 9);
    }
    return out;
}
}  // namespace within::dmb
