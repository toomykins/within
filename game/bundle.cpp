#include "bundle.h"

#include <fcntl.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "../proto/wire.h"
#include "gzip.h"

namespace within::game {

namespace {

constexpr uint32_t kIdKey = 0x45dd0ba6;  // enciphers the id in a record whose bytes are enciphered

bool readAt(int fd, size_t at, uint8_t* out, size_t n) {
    while (n) {
        const ssize_t got = ::pread(fd, out, n, off_t(at));
        if (got <= 0) return false;
        out += got, at += size_t(got), n -= size_t(got);
    }
    return true;
}

bool writeAll(int fd, const uint8_t* p, size_t n) {
    while (n) {
        const ssize_t put = ::write(fd, p, n);
        if (put <= 0) return false;
        p += put, n -= size_t(put);
    }
    return true;
}

class Tree {
public:
    void insert(uint32_t key) {
        int parent = -1, at = root_;
        while (at >= 0) {
            if (n_[size_t(at)].key == key) return;
            parent = at;
            at = n_[size_t(at)].kid[key > n_[size_t(at)].key];
        }
        int x = int(n_.size());
        n_.push_back({key, parent, {-1, -1}, true});
        if (parent < 0)
            root_ = x;
        else
            n_[size_t(parent)].kid[key > n_[size_t(parent)].key] = x;
        while (x != root_ && red(up(x))) {
            const int p = up(x), g = up(p);
            const int side = n_[size_t(g)].kid[1] == p;
            const int uncle = n_[size_t(g)].kid[!side];
            if (red(uncle)) {
                n_[size_t(p)].red = n_[size_t(uncle)].red = false;
                n_[size_t(g)].red = true;
                x = g;
                continue;
            }
            if (n_[size_t(p)].kid[!side] == x) {
                turn(p, side);
                x = p;
            }
            n_[size_t(up(x))].red = false;
            n_[size_t(g)].red = true;
            turn(g, !side);
        }
        n_[size_t(root_)].red = false;
    }
    std::vector<uint32_t> order() const {
        std::vector<uint32_t> out;
        out.reserve(n_.size());
        std::vector<int> todo;
        if (root_ >= 0) todo.push_back(root_);
        while (!todo.empty()) {
            const Node& n = n_[size_t(todo.back())];
            todo.pop_back();
            out.push_back(n.key);
            for (int k : n.kid)
                if (k >= 0) todo.push_back(k);
        }
        return out;
    }

private:
    struct Node {
        uint32_t key;
        int up;
        int kid[2];
        bool red;
    };
    int up(int x) const { return n_[size_t(x)].up; }
    bool red(int x) const { return x >= 0 && n_[size_t(x)].red; }
    // The node goes down to `side` and its other child takes its place.
    void turn(int x, int side) {
        Node& n = n_[size_t(x)];
        const int y = n.kid[!side];
        Node& m = n_[size_t(y)];
        n.kid[!side] = m.kid[side];
        if (m.kid[side] >= 0) n_[size_t(m.kid[side])].up = x;
        m.up = n.up;
        if (n.up < 0)
            root_ = y;
        else
            n_[size_t(n.up)].kid[n_[size_t(n.up)].kid[1] == x] = y;
        m.kid[side] = x;
        n.up = y;
    }
    std::vector<Node> n_;
    int root_ = -1;
};

}  // namespace

bool isCiphered(uint8_t kind) {
    return kind == 1 || kind == 2 || kind == 3 || kind == 5 || kind == 6 || kind == 11 || kind == 13;
}

bool RscFile::read(size_t at, uint8_t* out, size_t n) const {
    if (at + n > size) return false;
    if (open) return open->read(at, out, n);
    if (path.empty()) {
        std::memcpy(out, data + at, n);
    } else {
        const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
        const bool ok = fd >= 0 && readAt(fd, at, out, n);
        if (fd >= 0) ::close(fd);
        return ok;
    }
    return true;
}

OpenFile::~OpenFile() { ::close(fd); }

bool OpenFile::read(size_t at, uint8_t* out, size_t n) const {
    while (n) {
        const ssize_t got = ::pread(fd, out, n, off_t(at));
        if (got < 0) return false;
        if (got == 0) {
            std::memset(out, 0, n);
            return true;
        }
        out += got, at += size_t(got), n -= size_t(got);
    }
    return true;
}

Bundle::Bundle(const std::vector<uint32_t>& ordinals) {
    Tree t;
    for (uint32_t o : ordinals) t.insert(o);
    order = t.order();
    sorted = order;
    std::sort(sorted.begin(), sorted.end());
}

Bundle::~Bundle() {
    if (fd >= 0) ::close(fd);
}

bool Bundle::has(uint32_t ordinal) const { return std::binary_search(sorted.begin(), sorted.end(), ordinal); }

bool Bundle::read(size_t at, uint8_t* out, size_t n) const { return readAt(fd, at, out, n); }

Bundles::~Bundles() {
    stop_ = true;
    {
        std::lock_guard<std::mutex> l(m_);
        cv_.notify_all();
    }
    if (thread_.joinable()) thread_.join();
}

// The bytes of the files in `b` that were not asked for.
uint64_t Bundles::extra(const Bundle& b, const Bundle& asked) const {
    uint64_t n = 0;
    RscFile f;
    for (uint32_t o : b.sorted)
        if (!asked.has(o) && fileOf_(o, f)) n += f.size;
    return n;
}

std::shared_ptr<Bundle> Bundles::get(const std::vector<uint32_t>& ordinals) {
    auto b = std::make_shared<Bundle>(ordinals);
    for (const auto& k : kept_) {
        if (k->state == Bundle::Failed) continue;
        if (!std::all_of(b->sorted.begin(), b->sorted.end(), [&](uint32_t o) { return k->has(o); })) continue;
        const uint64_t more = extra(*k, *b);
        if (more && more * 100 / k->size > 10) continue;
        k->uses++;
        k->used = std::chrono::steady_clock::now();
        return k;
    }
    makeRoom();
    RscFile f;
    for (uint32_t o : b->order)
        if (fileOf_(o, f)) b->size += kRecordHead + f.name.size() + 1 + f.size;
    b->uses = 1;
    b->used = std::chrono::steady_clock::now();
    kept_.push_front(b);
    return b;
}

// Past ten bundles the ones nobody is being sent go, unless they have served twice and that was not long ago.
void Bundles::makeRoom() {
    constexpr size_t kKeep = 10;
    constexpr auto kLong = std::chrono::seconds(100);
    constexpr uint64_t kIdleBytes = 512u << 20;
    constexpr size_t kIdle = 64;  // each is an open file
    const auto now = std::chrono::steady_clock::now();
    const bool many = kept_.size() > kKeep;
    uint64_t bytes = 0;
    size_t idle = 0;
    kept_.remove_if([&](const std::shared_ptr<Bundle>& b) {
        if (b.use_count() > 1) return false;
        if (b->state == Bundle::Failed || (many && (b->uses <= 1 || now - b->used > kLong))) return true;
        return ++idle > kIdle || (bytes += b->packed) > kIdleBytes;
    });
}

void Bundles::build(const std::shared_ptr<Bundle>& b) {
    constexpr uint64_t kSmall = 64u << 10;
    if (b->state != Bundle::New) return;
    b->state = Bundle::Building;
    Job job{b, {}};
    for (uint32_t o : b->order) {
        RscFile f;
        if (fileOf_(o, f)) job.files.push_back(std::move(f));
    }
    if (b->size <= kSmall) {
        b->state = make(job) ? Bundle::Ready : Bundle::Failed;
        return;
    }
    std::lock_guard<std::mutex> l(m_);
    jobs_.push_back(std::move(job));
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    cv_.notify_one();
}

void Bundles::run() {
    std::unique_lock<std::mutex> l(m_);
    for (;;) {
        cv_.wait(l, [&] { return stop_ || !jobs_.empty(); });
        if (stop_) return;
        Job job = std::move(jobs_.front());
        jobs_.pop_front();
        l.unlock();
        const bool ok = make(job);
        job.bundle->state = ok ? Bundle::Ready : Bundle::Failed;
        job = {};
        l.lock();
    }
}

bool Bundles::make(Job& job) {
    constexpr uint64_t kSpare = 256u << 20;  // left free on the disk
    Bundle& b = *job.bundle;
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
    if (ec) return false;
    struct statvfs fs{};
    if (::statvfs(dir.c_str(), &fs) == 0 && uint64_t(fs.f_bavail) * fs.f_frsize < b.size + kSpare) return false;
    std::string name = (dir / "within-rsc-XXXXXX").string();
    b.fd = ::mkostemp(name.data(), O_CLOEXEC);
    if (b.fd < 0) return false;
    ::unlink(name.c_str());

    GzipWriter gz([&](const uint8_t* p, size_t n) { return writeAll(b.fd, p, n); });
    uint32_t id = net::kResIdStart;
    std::vector<uint8_t> part(64u << 10);
    for (const RscFile& f : job.files) {
        net::Bytes head;
        proto::put32(head, uint32_t(kRecordHead - 5 + f.name.size() + 1 + f.size));
        head.push_back(1);
        head.push_back(isCiphered(f.kind) ? uint8_t(f.kind | 0x80) : f.kind);
        proto::put32(head, f.id);
        if (isCiphered(f.kind)) net::ResourceCipher(kIdKey).encode(&head[6], 4);
        proto::put32(head, f.made);
        proto::put32(head, f.changed);
        proto::put32(head, f.size);
        head.insert(head.end(), f.name.begin(), f.name.end());
        head.push_back(0);
        id = net::resIdAdd(id, head.data() + 5, head.size() - 5);  // the id leaves the length and the 01 out
        if (!gz.write(head.data(), head.size())) return false;
        net::ResourceCipher cipher(f.id);
        for (size_t at = 0; at < f.size; at += part.size()) {
            const size_t n = std::min<size_t>(part.size(), f.size - at);
            if (stop_ || !f.read(at, part.data(), n)) return false;
            if (isCiphered(f.kind)) cipher.encode(part.data(), n);
            id = net::resIdAdd(id, part.data(), n);
            if (!gz.write(part.data(), n)) return false;
        }
        if (f.record) rsc_->dropResident(*f.record);
    }
    if (!gz.finish()) return false;
    b.id = id;
    b.packed = gz.out();
    return true;
}

}  // namespace within::game
