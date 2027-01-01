#include "sound.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "audio/clip.h"

using namespace fugue;

namespace bridge {
namespace {
constexpr double kMaxWorked = 60;  // seconds; what is longer is music, and as PCM it would be too much to send
constexpr int kStreamRate = 22050;
constexpr double kMaxStream = 180;

uint32_t le32(ByteSpan b, size_t at) {
    return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}
// An Ogg Vorbis file's length: the sample position of its last page over the rate in its first packet.
double oggSeconds(ByteSpan b) {
    const std::string_view s(reinterpret_cast<const char*>(b.data()), b.size());
    const size_t head = s.find("\x01vorbis"), last = s.rfind("OggS");
    if (head == s.npos || head + 16 > s.size() || last == s.npos || last + 14 > s.size()) return 0;
    const uint32_t rate = le32(b, head + 12);
    const uint64_t end = le32(b, last + 6) | uint64_t(le32(b, last + 10)) << 32;
    return rate && end < uint64_t(rate) * 86400 ? double(end) / rate : 0;
}
}  // namespace

bool playable(ByteSpan file, double frequency, double pan, Sound& out) {
    const bool plain = frequency == 0 || frequency == 1;
    if (audio::sniff(file) == "ogg") {
        const double seconds = oggSeconds(file);
        if ((plain && pan == 0) || seconds > kMaxWorked) {
            out = {Bytes(file.begin(), file.end()), false, seconds};
            return seconds > 0;
        }
    }
    const auto clip = audio::decode(file);
    if (!clip) return false;
    int rate = clip->rate, channels = clip->channels;
    std::vector<float> samples = clip->samples;
    if (clip->streamed()) {
        const auto song = clip->open(false);
        if (!song) return false;
        rate = clip->streamRate > 0 ? clip->streamRate : kStreamRate;
        channels = 2;
        size_t frames = 0, got = 1;
        while (got && double(frames) < kMaxStream * rate) {
            samples.resize((frames + size_t(rate)) * 2);
            got = song->read(rate, size_t(rate), samples.data() + frames * 2);
            frames += got;
        }
        samples.resize(frames * 2);
    }
    if (rate <= 0 || channels < 1 || channels > 2 || samples.empty()) return false;
    const size_t frames = samples.size() / size_t(channels);
    if (pan != 0) {
        const float left = float(pan > 0 ? 1 - pan : 1), right = float(pan < 0 ? 1 + pan : 1);
        std::vector<float> both(frames * 2);
        for (size_t i = 0; i < frames; i++) {
            both[i * 2] = left * samples[i * size_t(channels)];
            both[i * 2 + 1] = right * samples[i * size_t(channels) + size_t(channels) - 1];
        }
        samples = std::move(both);
        channels = 2;
    }
    if (frequency < 0)
        for (size_t a = 0, z = frames - 1; a < z; a++, z--)
            std::swap_ranges(&samples[a * size_t(channels)], &samples[a * size_t(channels)] + channels,
                             &samples[z * size_t(channels)]);
    if (!plain) {
        const double hz = std::fabs(frequency) <= 100 ? rate * std::fabs(frequency) : std::fabs(frequency);
        rate = int(std::clamp(hz, 100.0, 192000.0));
    }
    out = {audio::encodeWav16(rate, channels, samples), true, double(frames) / rate};
    return true;
}
}  // namespace bridge
