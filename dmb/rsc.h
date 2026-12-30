// .rsc resource container. Records are
// self-delimiting: [recLen u32][flags][kind][resID u32][mtime u32][mtime2 u32][dataLen u32][name\0][data].
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace within::dmb {

struct RscRecord {
    uint32_t id = 0;
    std::string name;
    uint8_t kind = 0;
    uint8_t flags = 0;
    size_t offset = 0;  // payload offset in the file (0 for a resynced stub)
    size_t length = 0;
    uint32_t mtime = 0;   // record write time
    uint32_t mtime2 = 0;  // source asset mtime
};

enum class RscError { None, Short, BadRecord };

struct RscArchive {
    std::vector<RscRecord> records;
    RscError error = RscError::None;  // set when parsing stopped early; records hold what was recovered
};

RscArchive parseRscArchive(std::span<const uint8_t> buf);

// Coarse media kind from the file extension: "icon", "image", "sound" or "file".
std::string kindForName(const std::string& name);

struct RscResource {
    int ordinal = 0;
    uint32_t resId = 0;
    std::string name;
    std::string kind;
    size_t offset = 0;
    size_t length = 0;
    uint8_t type = 0;  // the record's kind byte
    uint32_t mtime = 0, mtime2 = 0;
};

class MappedFile;

// Memory-mapped .rsc; payload bytes are not copied.
class Rsc {
public:
    ~Rsc();
    static std::unique_ptr<Rsc> load(const std::string& path, std::string* err);
    static std::unique_ptr<Rsc> parse(std::span<const uint8_t> data, std::string* err);

    uint32_t buildSig = 0, timestamp1 = 0, timestamp2 = 0;
    std::vector<RscResource> resources;
    std::span<const uint8_t> bytes(const RscResource& r) const;
    std::span<const uint8_t> mapped() const { return data_; }  // the whole file
    // Gives the kernel back the pages of a mapped file that were read (they fault in again on use); a no-op
    // for a parsed buffer. Resident file pages count toward RSS.
    void dropResident() const;
    void dropResident(const RscResource& r) const;

private:
    Rsc() = default;
    std::unique_ptr<MappedFile> file_;
    std::span<const uint8_t> data_;
};

}  // namespace within::dmb
