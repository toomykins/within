// A CPU profile of the thread that runs the world: one sample for each millisecond it computes, with the DM proc and
// instruction that ran and the native stack. Nothing runs and no timer exists until start(). within/tools/dmprofile.py
// reads the file.
#pragma once
#include <string>

namespace within::vm {
class Interp;
}

namespace within::vm::profile {

// Samples the calling thread into the file at `path` until stop(). False, with `err` set, when it cannot; a file that
// holds anything but a profile is left alone.
bool start(const std::string& path, std::string& err);
// Ends the profile and completes its file. Called by the thread that called start(); without one it does nothing.
void stop();

// An interpreter comes and goes. The one that lives is what the samples are of.
void attach(const Interp* in);
void detach(const Interp* in);

}  // namespace within::vm::profile
