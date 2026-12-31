// The files a client asks for travel as bundles: one gzip stream with a record per file, laid out as in a .rsc
// ([length u32][01][kind][id][made u32][changed u32][size u32][path\0][bytes]). A bundle waits in a temporary file and
// clients who ask for the same files share it.
#pragma once
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "../net/resid.h"
#include "dmb/rsc.h"

namespace within::game {

// A file on the world's disk that is held open while players are sent it.
struct OpenFile {
    explicit OpenFile(int f) : fd(f) {}
    ~OpenFile();
    OpenFile(const OpenFile&) = delete;
    OpenFile& operator=(const OpenFile&) = delete;
    // Reads bytes [at, at + n) as they are now. What the file no longer has reads as zeros.
    bool read(size_t at, uint8_t* out, size_t n) const;
    const int fd;
};

// One file of the world: a place in the .rsc, bytes the world holds, or a file on disk (what a player gave, or a large
// one the world sends).
struct RscFile {
    uint32_t id = 0xffffffffu;
    uint8_t kind = 0;
    std::string name;
    uint32_t size = 0, made = 0, changed = 0;
    const uint8_t* data = nullptr;
    const dmb::RscResource* record = nullptr;  // set when data is in the .rsc
    std::string path;                          // set when the bytes are on disk
    std::shared_ptr<const OpenFile> open;      // set when they are read from this
    // Reads bytes [at, at + n).
    bool read(size_t at, uint8_t* out, size_t n) const;
};

// Whether a file of this kind goes enciphered in a bundle and in answer to a client; one the world pushes does not.
bool isCiphered(uint8_t kind);

struct Bundle {
    enum State { New, Building, Ready, Failed };
    explicit Bundle(const std::vector<uint32_t>& ordinals);
    ~Bundle();
    Bundle(const Bundle&) = delete;
    Bundle& operator=(const Bundle&) = delete;
    bool has(uint32_t ordinal) const;
    bool read(size_t at, uint8_t* out, size_t n) const;

    std::vector<uint32_t> order;   // the ordinals as the records stand
    std::vector<uint32_t> sorted;  // and by number
    uint64_t size = 0;             // unpacked
    std::atomic<State> state{New};
    // Set once Ready.
    uint32_t id = 0;
    uint64_t packed = 0;
    int fd = -1;
    // The cache's.
    uint32_t uses = 0;
    std::chrono::steady_clock::time_point used;
};

class Bundles {
public:
    using FileOf = std::function<bool(uint32_t ordinal, RscFile&)>;  // false: the world has no bytes for it
    // `rsc` outlives this.
    Bundles(const dmb::Rsc* rsc, FileOf fileOf) : rsc_(rsc), fileOf_(std::move(fileOf)) {}
    ~Bundles();
    // The bundle for these ordinals, a recent one if it has them all and little else.
    std::shared_ptr<Bundle> get(const std::vector<uint32_t>& ordinals);
    // Has a New bundle made, on a thread of its own unless it is small.
    void build(const std::shared_ptr<Bundle>& b);
    void forget() { kept_.clear(); }
    size_t kept() const { return kept_.size(); }

private:
    struct Job {
        std::shared_ptr<Bundle> bundle;
        std::vector<RscFile> files;
    };
    static constexpr size_t kRecordHead = 5 + 17;  // before the path
    uint64_t extra(const Bundle& b, const Bundle& asked) const;
    void makeRoom();
    bool make(Job& job);
    void run();

    const dmb::Rsc* rsc_;
    FileOf fileOf_;
    std::list<std::shared_ptr<Bundle>> kept_;  // newest first
    std::thread thread_;
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<Job> jobs_;
    std::atomic<bool> stop_{false};
};

}  // namespace within::game
