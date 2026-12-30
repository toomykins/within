#include "rsc.h"

#include <algorithm>
#include <cctype>

#include "internal.h"

namespace within::dmb {

namespace {
constexpr int64_t kHeaderLen = 0x16;
constexpr int64_t kRecLenAdjust = 5;

uint32_t rd32(std::span<const uint8_t> b, int64_t o) {
    return uint32_t(b[o]) | uint32_t(b[o + 1]) << 8 | uint32_t(b[o + 2]) << 16 | uint32_t(b[o + 3]) << 24;
}

bool readCString(std::span<const uint8_t> b, int64_t off, std::string* s, int64_t* next) {
    for (int64_t i = off; i < int64_t(b.size()); i++) {
        if (b[i] == 0) {
            s->assign(reinterpret_cast<const char*>(b.data()) + off, size_t(i - off));
            *next = i + 1;
            return true;
        }
    }
    return false;
}

RscError parseRecord(std::span<const uint8_t> buf, int64_t off, RscRecord* rec, int64_t* next) {
    const int64_t n = int64_t(buf.size());
    if (off + kHeaderLen + 1 > n) return RscError::Short;
    int64_t recLen = rd32(buf, off);
    int64_t dataLen = rd32(buf, off + 0x12);
    std::string name;
    int64_t dataStart;
    if (!readCString(buf, off + kHeaderLen, &name, &dataStart)) return RscError::Short;
    if (dataLen < 0 || dataLen > n - dataStart) return RscError::Short;
    int64_t dataEnd = dataStart + dataLen;
    if (recLen != (dataEnd - off) - kRecLenAdjust) return RscError::BadRecord;
    rec->id = rd32(buf, off + 6);
    rec->name = std::move(name);
    rec->kind = buf[off + 5];
    rec->flags = buf[off + 4];
    rec->offset = size_t(dataStart);
    rec->length = size_t(dataLen);
    rec->mtime = rd32(buf, off + 0x0a);
    rec->mtime2 = rd32(buf, off + 0x0e);
    *next = dataEnd;
    return RscError::None;
}

bool plausibleName(const std::string& s) {
    if (s.empty()) return false;
    for (unsigned char c : s)
        if (c < 0x20 || c > 0x7e) return false;
    return true;
}

bool selfConsistentAt(std::span<const uint8_t> buf, int64_t off) {
    RscRecord r;
    int64_t next;
    if (parseRecord(buf, off, &r, &next) != RscError::None || !plausibleName(r.name)) return false;
    if (next == int64_t(buf.size())) return true;
    RscRecord r2;
    int64_t n2;
    return parseRecord(buf, next, &r2, &n2) == RscError::None;
}

bool resync(std::span<const uint8_t> buf, int64_t off, RscRecord* bad, int64_t* resume) {
    const int64_t n = int64_t(buf.size());
    if (off + kHeaderLen + 1 > n) return false;
    std::string name;
    int64_t dummy;
    if (!readCString(buf, off + kHeaderLen, &name, &dummy)) return false;
    bad->id = rd32(buf, off + 6);
    bad->name = std::move(name);
    bad->kind = buf[off + 5];
    bad->flags = buf[off + 4];
    bad->mtime = rd32(buf, off + 0x0a);
    bad->mtime2 = rd32(buf, off + 0x0e);
    for (int64_t cand = off + kHeaderLen + 1; cand < n; cand++) {
        if (selfConsistentAt(buf, cand)) {
            *resume = cand;
            return true;
        }
    }
    return false;
}
}  // namespace

RscArchive parseRscArchive(std::span<const uint8_t> buf) {
    RscArchive ar;
    const int64_t n = int64_t(buf.size());
    for (int64_t off = 0; off < n;) {
        if (off + 5 <= n && buf[size_t(off) + 4] == 0 && int64_t(rd32(buf, off)) <= n - off - 5) {
            off += 5 + int64_t(rd32(buf, off));  // a block the compiler has freed
            continue;
        }
        RscRecord rec;
        int64_t next;
        RscError err = parseRecord(buf, off, &rec, &next);
        if (err != RscError::None) {
            if (err == RscError::BadRecord) {
                RscRecord bad;
                int64_t resume;
                if (resync(buf, off, &bad, &resume)) {
                    ar.records.push_back(std::move(bad));
                    off = resume;
                    continue;
                }
            }
            ar.error = err;
            return ar;
        }
        ar.records.push_back(std::move(rec));
        off = next;
    }
    if (ar.records.empty()) ar.error = RscError::Short;
    return ar;
}

std::string kindForName(const std::string& name) {
    size_t i = name.rfind('.');
    if (i == std::string::npos) return "file";
    std::string ext = name.substr(i + 1), lower = name;
    for (auto& c : ext) c = char(std::tolower((unsigned char)c));
    for (auto& c : lower) c = char(std::tolower((unsigned char)c));
    if (ext == "dmi" || ext == "png" || ext == "gif" || ext == "jpg" || ext == "jpeg" || ext == "bmp")
        return (lower.size() >= 4 && lower.compare(lower.size() - 4, 4, ".dmi") == 0) ? "icon" : "image";
    if (ext == "ogg" || ext == "wav" || ext == "mid" || ext == "midi" || ext == "mp3" || ext == "raw") return "sound";
    return "file";
}

Rsc::~Rsc() = default;

std::unique_ptr<Rsc> Rsc::parse(std::span<const uint8_t> data, std::string* err) {
    RscArchive ar = parseRscArchive(data);
    if (ar.records.empty()) {
        *err = "rsc: no records";
        return nullptr;
    }
    std::unique_ptr<Rsc> r(new Rsc());
    r->data_ = data;
    r->timestamp1 = ar.records.front().mtime;
    r->timestamp2 = ar.records.front().mtime2;
    r->buildSig = ar.records.back().id;
    r->resources.reserve(ar.records.size());
    int i = 0;
    for (auto& rec : ar.records) {
        r->resources.push_back(RscResource{i++, rec.id, rec.name, kindForName(rec.name), rec.offset, rec.length,
                                           rec.kind, rec.mtime, rec.mtime2});
    }
    return r;
}

std::unique_ptr<Rsc> Rsc::load(const std::string& path, std::string* err) {
    auto f = MappedFile::open(path, err);
    if (!f) return nullptr;
    auto r = parse(f->bytes(), err);
    if (r) {
        r->file_ = std::move(f);
        r->dropResident();  // parsing touched the page of every record header
    }
    return r;
}

void Rsc::dropResident() const {
    if (file_) file_->dropResident(data_.data(), data_.size());
}

void Rsc::dropResident(const RscResource& r) const {
    if (file_ && r.offset + r.length <= data_.size()) file_->dropResident(data_.data() + r.offset, r.length);
}

std::span<const uint8_t> Rsc::bytes(const RscResource& r) const {
    if (r.offset + r.length > data_.size()) return {};
    return data_.subspan(r.offset, r.length);
}

}  // namespace within::dmb
