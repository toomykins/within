#include <cstdio>

#include "internal.h"

#if defined(__unix__) || defined(__APPLE__)
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace within::dmb {

std::unique_ptr<MappedFile> MappedFile::open(const std::string& path, std::string* err) {
    std::unique_ptr<MappedFile> f(new MappedFile());
#if defined(__unix__) || defined(__APPLE__)
    int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) {
        *err = "open " + path + " failed";
        return nullptr;
    }
    struct stat st;
    if (::fstat(fd, &st) != 0) {
        ::close(fd);
        *err = "stat " + path + " failed";
        return nullptr;
    }
    f->size_ = static_cast<size_t>(st.st_size);
    if (f->size_ > 0) {
        void* m = ::mmap(nullptr, f->size_, PROT_READ, MAP_PRIVATE, fd, 0);
        if (m == MAP_FAILED) {
            ::close(fd);
            *err = "mmap " + path + " failed";
            return nullptr;
        }
        f->map_ = m;
        f->data_ = static_cast<const uint8_t*>(m);
    }
    ::close(fd);
    return f;
#else
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) {
        *err = "open " + path + " failed";
        return nullptr;
    }
    std::fseek(fp, 0, SEEK_END);
    long n = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    f->fallback_.resize(static_cast<size_t>(n));
    if (n > 0 && std::fread(f->fallback_.data(), 1, f->fallback_.size(), fp) != f->fallback_.size()) {
        std::fclose(fp);
        *err = "read " + path + " failed";
        return nullptr;
    }
    std::fclose(fp);
    f->data_ = f->fallback_.data();
    f->size_ = f->fallback_.size();
    return f;
#endif
}

void MappedFile::dropResident(const uint8_t* p, size_t len) const {
#if defined(__unix__) || defined(__APPLE__)
    if (!map_ || p < data_ || p + len > data_ + size_) return;
    // After the first drop the file is read in scattered pieces: no fault-around, or a few reads map in all of it.
    if (!random_) {
        random_ = true;
        ::madvise(map_, size_, MADV_RANDOM);
    }
    const uintptr_t page = static_cast<uintptr_t>(::sysconf(_SC_PAGESIZE));
    uintptr_t lo = (reinterpret_cast<uintptr_t>(p) + page - 1) & ~(page - 1);
    uintptr_t hi = (reinterpret_cast<uintptr_t>(p) + len) & ~(page - 1);
    if (hi > lo) ::madvise(reinterpret_cast<void*>(lo), hi - lo, MADV_DONTNEED);
#else
    (void)p;
    (void)len;
#endif
}

MappedFile::~MappedFile() {
#if defined(__unix__) || defined(__APPLE__)
    if (map_) ::munmap(map_, size_);
#endif
}

}  // namespace within::dmb
