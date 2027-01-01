#pragma once
#include <cstdint>
#include <string>

namespace fugue::model::anomaly {
bool on();
void frame(uint16_t type, uint64_t resyncTick, int64_t ns);  // each ingested frame
void note(const char* kind, const std::string& detail);
}  // namespace fugue::model::anomaly
