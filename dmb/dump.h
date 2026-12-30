// Canonical text form of every loader table (see tools/dmbdump.cpp).
#pragma once
#include <span>
#include <string>

#include "dmb.h"

namespace within::dmb {

std::string dumpDmb(const Dmb& d, bool withInstrs);
std::string dumpRsc(std::span<const uint8_t> data);

}  // namespace within::dmb
