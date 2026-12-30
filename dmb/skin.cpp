#include "skin.h"

namespace within::dmb {

uint8_t encryptByte(uint8_t plain, int off) { return uint8_t(plain ^ uint8_t(off)); }

std::vector<uint8_t> encryptRun(std::span<const uint8_t> plain, int off) {
    std::vector<uint8_t> out(plain.size());
    uint8_t k = uint8_t(off);
    for (size_t i = 0; i < plain.size(); i++) {
        out[i] = uint8_t(plain[i] ^ k);
        k = uint8_t(k + 9);
    }
    return out;
}

std::vector<uint8_t> encodeStringTable(const std::vector<EncStringRecord>& recs, int startOff, int* endOff) {
    std::vector<uint8_t> out;
    int off = startOff;
    for (const EncStringRecord& r : recs) {
        const int n = int(r.value.size());
        out.push_back(encryptByte(uint8_t(n), off));
        out.push_back(encryptByte(r.id, off + 1));
        std::vector<uint8_t> body =
            encryptRun({reinterpret_cast<const uint8_t*>(r.value.data()), r.value.size()}, off + 2);
        out.insert(out.end(), body.begin(), body.end());
        off += 2 + n;
    }
    if (endOff) *endOff = off;
    return out;
}

}  // namespace within::dmb
