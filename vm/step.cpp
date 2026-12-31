// The scheduler driven one tick at a time, for a host that owns the clock. boot() runs the same loop to
// completion with no clock of its own; these two split it at the tick boundary.
#include "interp.h"
#include "ops.h"

namespace within::vm {

void Interp::startWorld() {
    ProcInfo* wn = prog.worldNew();
    initWorld();
    tickStartNs_ = wallNs();
    netSeq_ = netSeqStart;
    if (!wn) {  // a world that declares no /world/New still has a map and clients
        bootDone = true;
        return;
    }
    Frame* f = enter(nullptr, wn, world(), nullptr, 0);
    bootTask = newTask(f);
    queueWorldNew(bootTask);
}

bool Interp::stepTick(const std::function<void()>* commands) {
    if (ended()) return false;
    cutTurfs_.clear();
    if (!bootTick_) beginTick();
    bool answered = commands == nullptr;
    while (!endNow_) {
        if (ready_.empty()) {
            if (answered) break;
            answered = true;
            (*commands)();
            continue;
        }
        runNext();
    }
    if (ending_ != Ending::None) {
        saveSync(*this);
        return false;
    }
    advance(1);
    return true;
}

}  // namespace within::vm
