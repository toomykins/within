// Files a player gives the world for an `as file`, `icon` or `sound` argument or input(), on message 0x0028 both ways:
//   c2s offer    [resID u32][ffffffff][0 u32][packets + 1 u32][01][size u32][kind u8][name\0][\0][0]
//   s2c request  [resID][ffffffff][00][packet u32], or [resID][ffffffff][02]: refused, [01]: held already
//   c2s data     [resID][ffffffff][packet u32][packets + 1 u32][offset u32][bytes]
//   s2c done     0x0029 [ordinal u32]: its place in the resource list, 0xffff when refused
// The client then answers the input() or runs the verb, naming that place. The bytes wait on disk, not in memory.
#include <unistd.h>

#include <filesystem>
#include <fstream>

#include "game.h"
#include "../net/resid.h"

namespace within::game {

namespace {

constexpr uint16_t kTypeUpload = 0x0028, kTypeUploadDone = 0x0029;
constexpr uint32_t kEmptyId = 0xffffffffu;  // the resID of no bytes
constexpr size_t kPacket = 0x7fe00;
constexpr size_t kMaxGiven = 64u << 20, kMaxGivenTotal = 512u << 20, kMaxGivenFiles = 4096;

}  // namespace

Bytes Game::givenBytes(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), {});
}

void Game::dropGiven() {
    std::error_code ec;
    if (!givenDir_.empty()) std::filesystem::remove_all(givenDir_, ec);
    givenDir_.clear();
}

void Game::uploadDrop(Session& s) {
    if (!s.upload.resId) return;
    ::unlink(s.upload.path.c_str());
    givenBytes_ -= s.upload.size;
    s.upload = {};
}

void Game::uploadDone(Session& s, uint32_t ordinal) {
    Bytes b;
    proto::put32(b, ordinal);
    sendUi(s, kTypeUploadDone, b);
}

void Game::onUpload(Session& s, const Bytes& b) {
    if (b.size() < 17) return;
    const uint32_t id = proto::le32(&b[0]), packet = proto::le32(&b[8]), total = proto::le32(&b[12]);
    auto say = [&](uint8_t what, uint32_t from) {
        Bytes out;
        proto::put32(out, id);
        proto::put32(out, 0xffffffffu);
        out.push_back(what);
        if (what == 0) proto::put32(out, from);
        sendUi(s, kTypeUpload, out);
    };
    auto refuse = [&] {
        uploadDrop(s);
        say(2, 0);
        uploadDone(s, kNoFile);
    };
    auto place = [&]() -> uint32_t {
        for (uint32_t i = 0; i < dmb_->resourceRefs.size(); i++)
            if (dmb_->resourceRefs[i].resId == id) return i;
        for (size_t i = 0; i < mint_.size(); i++)
            if (mint_[i].resId == id) return uint32_t(dmb_->resourceRefs.size() + i);
        return kNoFile;
    };
    Session::Upload& u = s.upload;
    if (packet == 0) {  // an offer
        if (b.size() < 23) return;
        uploadDrop(s);
        const uint32_t size = proto::le32(&b[17]);
        const char* text = reinterpret_cast<const char*>(&b[22]);
        std::string name(text, strnlen(text, b.size() - 22));
        name.erase(0, name.find_last_of("/\\") + 1);
        // The world's client/AllowUpload() decides; without one every file is taken.
        const DmString* nm = heap_.strings().find("AllowUpload");
        int ct = s.client.isHeap() ? interp_->typeOf(s.client) : -1;
        if (vm::ProcInfo* p = nm && ct >= 0 ? interp_->prog.findProc(ct, nm) : nullptr) {
            Value ok = interp_->callFromNative(p, s.client, {interp_->str(name), Value::number(float(size))}, s.mob);
            if (s.phase == Session::Phase::Closed) return;
            if (!truthy(ok)) return refuse();
        }
        if (uint32_t at = place(); at != kNoFile && id != kEmptyId) {  // here already, under the name it came with
            say(1, 0);
            sendMintExtension(s);
            return uploadDone(s, at);
        }
        if (size > kMaxGiven || givenBytes_ + size > kMaxGivenTotal || givenSeq_ >= kMaxGivenFiles ||
            total != (size + kPacket - 1) / kPacket + 1 || (size == 0) != (id == kEmptyId) || id == 0)
            return refuse();
        if (givenDir_.empty()) {
            std::string dir = (std::filesystem::temp_directory_path() / "within-XXXXXX").string();
            if (!mkdtemp(dir.data())) return refuse();
            givenDir_ = dir;
        }
        u = {id, b[21], size, 0, 1, total - 1, name, givenDir_ + "/" + std::to_string(++givenSeq_)};
        givenBytes_ += size;
        if (!std::ofstream(u.path, std::ios::binary)) return refuse();
        if (size) return say(0, 1);
    } else {
        if (b.size() < 21 || !u.resId || id != u.resId || packet != u.next) return;
        const size_t n = b.size() - 20;
        if (proto::le32(&b[16]) != u.got || n != std::min<size_t>(kPacket, u.size - u.got)) return refuse();
        std::ofstream f(u.path, std::ios::binary | std::ios::app);
        f.write(reinterpret_cast<const char*>(&b[20]), std::streamsize(n));
        f.close();
        if (!f) return refuse();
        u.got += uint32_t(n);
        if (u.next++ < u.packets) return say(0, u.next);
        if (net::resId(givenBytes(u.path)) != id) return refuse();
    }
    if (uint32_t at = place(); at != kNoFile) {  // another player gave it meanwhile
        uploadDrop(s);
        sendMintExtension(s);
        return uploadDone(s, at);
    }
    if (dmb_->resourceRefs.size() + mint_.size() == kNoFile) mint_.push_back({0xffffffffu, 0, "", {}, "", 0});
    mintAt_.try_emplace(id, uint32_t(mint_.size()));
    mint_.push_back({id, u.kind, u.name, {}, u.path, u.size, uint32_t(std::time(nullptr))});
    log("session " + s.ckey + " gave " + u.name + ", " + std::to_string(u.size) + " bytes");
    u = {};
    sendMintExtension(s);
    uploadDone(s, uint32_t(dmb_->resourceRefs.size() + mint_.size() - 1));
}

// The file at a place of the resource list the client was told of; null for any other.
Value Game::givenValue(const Session& s, uint32_t ordinal) {
    const size_t base = dmb_->resourceRefs.size();
    if (ordinal < base) return interp_->prog.resourceValue(dmb_->resourceRefs[ordinal].resId);
    if (ordinal - base >= s.minted || ordinal - base >= mint_.size() || ordinal == kNoFile) return Value();
    const Minted& m = mint_[ordinal - base];
    if (!m.given.empty()) return interp_->givenFile(m.given, m.name);
    return m.name.empty() ? Value() : interp_->fileValue(m.name);
}

}  // namespace within::game
