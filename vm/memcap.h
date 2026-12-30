// A hard memory cap for a host process (within_d, within_vmrun): when resident memory crosses the limit the
// process prints where the DM code was and what holds the memory, then exits non-zero. It is a stop, not a pacer:
// nothing here collects, trims or slows the world, so a leak shows up as the stop it causes.
#pragma once

#include <atomic>
#include <cstdint>
#include <string>

namespace within::vm {

class Interp;

// Raised by the watcher thread when resident memory crosses the limit. The interpreter looks at it on backward
// jumps, so a loop that never yields still reaches memCapCheck.
extern std::atomic<bool> gMemCapTripped;

// Reads a -memlimit value: "auto" (70% of MemTotal), "off" or "0" (no cap), "NN%" of MemTotal, or a size such as
// "8GiB", "512MiB", "2G" or a byte count. false with a message when the text is none of those.
bool parseMemLimit(const std::string& spec, uint64_t& bytes, std::string& err);

uint64_t memTotalBytes();  // MemTotal of /proc/meminfo, 0 when unreadable
uint64_t residentBytes();  // VmRSS of this process

// What holds the memory, largest first: the DM stack, heap objects by kind and by type, lists, strings, icon
// caches, resources. Reads interpreter state, so it runs on the game thread.
std::string memoryReport(Interp& in, uint64_t rssBytes, uint64_t limitBytes);

// One line of the same owners for -memlog. full walks the heap like the cap report does (cost grows with the world);
// otherwise it reads counters only: byte figures show "-", and the line carries counts, malloc in use and RSS.
std::string memoryOwnerLine(Interp& in, bool full);

// Starts a watcher thread that polls resident memory (limit 0 starts nothing). On a crossing it raises a flag
// for the game thread to find in memCapCheck. If the game thread has not answered within a few seconds, because
// it is inside one long DM proc, the watcher prints the DM stack and the totals itself and exits.
void memCapStart(uint64_t limitBytes, Interp* (*interp)());

// Called from the game thread between steps or ticks. If the limit was crossed it prints the full report to
// stderr and ends the process with exit status 70; it does not return.
void memCapCheck(Interp& in);

}  // namespace within::vm
