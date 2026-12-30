#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "dmb.h"

namespace within::dmb {

class MappedFile {
public:
    static std::unique_ptr<MappedFile> open(const std::string& path, std::string* err);
    ~MappedFile();
    std::span<const uint8_t> bytes() const { return {data_, size_}; }
    // madvise(DONTNEED) on the whole pages inside [p, p+len): a private read-only mapping refaults from the file.
    void dropResident(const uint8_t* p, size_t len) const;

private:
    MappedFile() = default;
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    void* map_ = nullptr;
    mutable bool random_ = false;
    std::vector<uint8_t> fallback_;
};

}  // namespace within::dmb
