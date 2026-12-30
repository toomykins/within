// Memory accounting for within_vmrun -stats (memstats.cpp).
#pragma once

#include <cstddef>

namespace within::vm {

// malloc bytes in use (arena plus mmapped chunks) at three points of start-up.
struct MemPhases {
    size_t start = 0, afterLoad = 0, afterProgram = 0, afterWorld = 0;
};

size_t mallocInUse();

}  // namespace within::vm
