// Fixed-size block pool: headers of lists and datums are numerous, equal-sized and short-lived.
#pragma once

#include <cstddef>
#include <cstdlib>
#include <new>
#include <vector>

namespace within {

#ifdef WITHIN_NO_POOL

class Pool {
public:
    explicit Pool(size_t blockSize, size_t = 0) : blockSize_(blockSize) {}
    void* alloc() { return std::malloc(blockSize_); }
    void free(void* p) noexcept { std::free(p); }
    size_t chunkBytes() const { return 0; }
    size_t blockSize() const { return blockSize_; }

private:
    size_t blockSize_;
};

#else

class Pool {
public:
    explicit Pool(size_t blockSize, size_t blocksPerChunk = 1024)
        : blockSize_(blockSize < sizeof(Free) ? sizeof(Free) : blockSize), perChunk_(blocksPerChunk) {}
    Pool(const Pool&) = delete;
    Pool& operator=(const Pool&) = delete;
    ~Pool() {
        for (void* c : chunks_) std::free(c);
    }

    void* alloc() {
        if (free_) {
            Free* f = free_;
            free_ = f->next;
            return f;
        }
        if (bump_ == end_) grow();
        void* p = bump_;
        bump_ += blockSize_;
        return p;
    }

    void free(void* p) noexcept {
        Free* f = static_cast<Free*>(p);
        f->next = free_;
        free_ = f;
    }

    // Bytes held from malloc, in use or not.
    size_t chunkBytes() const { return chunks_.size() * blockSize_ * perChunk_; }
    size_t blockSize() const { return blockSize_; }

private:
    struct Free {
        Free* next;
    };

    void grow() {
        // Room behind the last block for a read of 16 bytes that starts in it.
        char* c = static_cast<char*>(std::malloc(blockSize_ * perChunk_ + 16));
        if (!c) throw std::bad_alloc();
        chunks_.push_back(c);
        bump_ = c;
        end_ = c + blockSize_ * perChunk_;
    }

    size_t blockSize_;
    size_t perChunk_;
    Free* free_ = nullptr;
    char* bump_ = nullptr;
    char* end_ = nullptr;
    std::vector<void*> chunks_;
};

#endif

}  // namespace within
