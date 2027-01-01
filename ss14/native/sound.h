// A sound file as OpenDream's client can play it: Ogg Vorbis or 16-bit WAV. That client has no pan and no pitch, so
// both are worked into the samples.
#pragma once
#include "net/bytes.h"

namespace bridge {
struct Sound {
    fugue::Bytes data;
    bool wav = false;
    double seconds = 0;
};
// frequency as in DM: 0 or 1 is the file's own, up to 100 a multiple, above that a rate in Hz; negative plays
// backwards. pan is -1..1. false when the file is of a kind that cannot be read.
bool playable(fugue::ByteSpan file, double frequency, double pan, Sound& out);
}  // namespace bridge
