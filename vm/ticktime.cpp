#include <cmath>

#include "interp.h"

namespace within::vm {

int64_t Interp::wallNs() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

void Interp::beginTick() {
    bootTick_ = false;
    tickStartNs_ = wallNs();
    tickStartInstrs_ = stats.instrs;
}

double Interp::wallDs() const {
    static const auto at0 = std::chrono::system_clock::now();
    auto since = [](std::chrono::system_clock::time_point t) {
        return double(std::chrono::duration_cast<std::chrono::microseconds>(t.time_since_epoch()).count()) / 1e5 -
               946684800.0 * 10.0;
    };
    double skipped = double(idleSkippedMs_) / 100.0;
    if (virtualTickClock) return since(at0) + double(stats.instrs) * kVirtNsPerInstr / 1e8 + skipped;
    return since(std::chrono::system_clock::now()) + skipped;
}

double Interp::tickUsage() const {
    if (bootTick_) return kBootTickUsage;
    double ns =
        virtualTickClock ? double(stats.instrs - tickStartInstrs_) * kVirtNsPerInstr : double(wallNs() - tickStartNs_);
    return 100.0 * ns / (double(tickLagMs_) * 1e6);
}

double Interp::cpuAverage() const {
    double sum = 0;
    for (double u : cpuRing_) sum += u;
    return sum / double(kCpuWindow);
}

}  // namespace within::vm
