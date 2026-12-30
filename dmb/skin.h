// Mouse-event flag bits and the string-table encoder.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace within::dmb {

// atom.mouse_* event flags carried in a click/mouse message.
constexpr uint32_t kMouseEventFlagClick = 0x00000004;
constexpr uint32_t kMouseEventFlagDblClick = 0x00000008;
constexpr uint32_t kMouseEventFlagMouseUp = 0x00200000;
constexpr uint32_t kMouseEventFlagMouseDown = 0x00400000;
constexpr uint32_t kMouseEventFlagMouseDrop = 0x00800000;
constexpr uint32_t kMouseEventFlagMouseDrag = 0x01000000;
constexpr uint32_t kMouseEventFlagHover = 0x02000000;
constexpr uint32_t kMouseEventFlag2MouseMove = 0x00000001;
constexpr uint32_t kMouseEventFlag2MouseWheel = 0x00000002;

struct EncStringRecord {
    uint8_t id = 0;
    std::string value;
};
uint8_t encryptByte(uint8_t plain, int off);
// The positional cipher of the string region: key starts at off, +9 per byte.
std::vector<uint8_t> encryptRun(std::span<const uint8_t> plain, int off);
std::vector<uint8_t> encodeStringTable(const std::vector<EncStringRecord>& recs, int startOff, int* endOff);

}  // namespace within::dmb
