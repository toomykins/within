// Files on their way to a client, message 0x009f. Everything a client is given, the bundles that answer its
// declarations (0x003c) and the files the world pushes, stands in one queue: a file is offered when the client has
// taken or turned down the one before. The answer to an offer is
//   [id u32][ffffffff][00][packet u32]  send it; the packets follow one another without being asked for again
//   [id u32][ffffffff][01]              the client has it; [02]: it does not want it
// and packet 0 of a file that is in no queue has it offered, by its whole path, and sent at once.
#include <algorithm>

#include "game.h"
#include "../proto/resource_msgs.h"

namespace within::game {

namespace {

constexpr size_t kPacket = proto::kMaxResourcePacketData;
constexpr const char* kLoad = "##action=load_rsc";
constexpr uint8_t kBundle = 0x0a;
using Clock = std::chrono::steady_clock;

uint32_t rd32(const Bytes& b, size_t at) { return proto::le32(&b[at]); }

}  // namespace

RscFile Game::fileOf(const dmb::RscResource& r) const {
    RscFile f;
    f.id = r.resId, f.kind = r.type, f.name = r.name, f.size = uint32_t(r.length);
    f.made = r.mtime, f.changed = r.mtime2;
    f.data = rsc_->bytes(r).data(), f.record = &r;
    return f;
}

// The bytes stay where they are when mint_ or pushed_ grows: a vector that moves keeps its buffer.
RscFile Game::fileOf(const Minted& m) const {
    RscFile f;
    f.id = m.resId, f.kind = m.kind, f.name = m.name, f.made = m.made, f.path = m.given;
    f.size = uint32_t(m.given.empty() && !m.open ? m.data.size() : m.size);
    f.data = m.data.data(), f.open = m.open;
    return f;
}

bool Game::fileAt(uint32_t ordinal, RscFile& f) const {
    if (ordinal < dmb_->resourceRefs.size()) {
        const auto it = rscIndex_.find(dmb_->resourceRefs[ordinal].resId);
        if (it == rscIndex_.end()) return false;
        f = fileOf(rsc_->resources[it->second]);
        return true;
    }
    const size_t i = ordinal - dmb_->resourceRefs.size();
    if (i >= mint_.size() || mint_[i].resId == 0xffffffffu) return false;
    f = fileOf(mint_[i]);
    return true;
}

bool Game::fileById(uint32_t id, RscFile& f) const {
    if (const auto it = rscIndex_.find(id); it != rscIndex_.end()) {
        f = fileOf(rsc_->resources[it->second]);
        return true;
    }
    if (const auto it = mintAt_.find(id); it != mintAt_.end()) {
        f = fileOf(mint_[it->second]);
        return true;
    }
    for (const Minted& m : pushed_)
        if (m.resId == id) {
            f = fileOf(m);
            return true;
        }
    return false;
}

// The client cannot be given what it asked for. Its session ends the way of any lost connection.
void Game::refuseClient(Session& s, const std::string& why) {
    log("session " + s.ckey + " dropped: " + why);
    s.rscWaiting.clear();
    s.rscWords = 0;
    s.rscActive.clear();
    s.rscRefused = true;
    sendFrame(s, 0x0000, {2, 0});
    if (server_) server_->close(s.id);
}

void Game::handleResourceAnnounce(Session& s, const Bytes& body) {
    if (s.rscRefused) return;
    constexpr size_t kDirect = 1999;  // the largest file that goes without a bundle, when it is asked for alone
    s.rscDecls++;
    std::vector<uint32_t> ords((body.size() + 3) / 4);
    for (size_t p = 0; p < ords.size(); p++) ords[p] = p * 4 + 4 <= body.size() ? rd32(body, p * 4) : 0;
    const size_t listed = dmb_->resourceRefs.size() + mint_.size();
    for (uint32_t o : ords)
        if (o >= listed)
            return refuseClient(s, "it asked for resource " + std::to_string(o) + " of " + std::to_string(listed));
    if (!roomFor(s, std::min(ords.size(), listed))) return;
    Session::Transfer t;
    t.params = kLoad;
    if (ords.size() != 1 || !fileAt(ords[0], t.file) || t.file.size > kDirect) {
        t.file = {};
        t.bundle = bundles_->get(ords);
    }
    queueTransfer(s, std::move(t));
}

// Whether a bundle of this many files can wait. The queue fills only for a client that asks again and again and takes
// nothing.
bool Game::roomFor(const Session& s, size_t files) const {
    const size_t listed = dmb_->resourceRefs.size() + mint_.size();
    return s.rscWords + files < 65536 + 4 * listed;
}

Session::Transfer Game::unqueue(Session& s, std::deque<Session::Transfer>::iterator at) {
    Session::Transfer t = std::move(*at);
    s.rscWords -= t.words();
    s.rscWaiting.erase(at);
    return t;
}

void Game::queueTransfer(Session& s, Session::Transfer t) {
    if (s.rscRefused || !roomFor(s, 0)) return;
    s.rscWords += t.words();
    s.rscWaiting.push_back(std::move(t));
    offerNext(s);
}

// Offers the first waiting file, unless another is offered or being sent.
void Game::offerNext(Session& s) {
    while (!s.rscWaiting.empty()) {
        Session::Transfer& t = s.rscWaiting.front();
        if (t.bundle) bundles_->build(t.bundle);
        if (!s.rscActive.empty() || t.sent) return;
        if (t.bundle && t.bundle->state == Bundle::Failed) return refuseClient(s, "no bundle could be made for it");
        if (t.bundle && t.bundle->state != Bundle::Ready) return;
        if (sendOffer(s, t)) return;
        unqueue(s, s.rscWaiting.begin());  // an empty file: the offer was all of it
    }
}

// False when there is nothing to send after the offer.
bool Game::sendOffer(Session& s, Session::Transfer& t) {
    proto::ResourceOffer o;
    o.resId = t.id();
    o.packetTotal = proto::resourcePacketTotal(size_t(t.size()));
    o.params = t.params;
    if (t.bundle) {
        o.size = uint32_t(t.bundle->size);
        o.kindByte = kBundle;
        o.name = "resources";
        o.compressed = true;
        o.wireLength = uint32_t(t.bundle->packed);
    } else {
        o.size = t.file.size;
        // What the client asked for goes enciphered, what the world pushes does not.
        t.ciphered = isCiphered(t.file.kind) && (t.params.empty() || t.params == kLoad);
        t.cipher = net::ResourceCipher(t.file.id);
        o.kindByte = t.ciphered ? uint8_t(t.file.kind | 0x80) : t.file.kind;
        o.name = t.params.empty() ? t.file.name : t.file.name.substr(t.file.name.find_last_of("/\\") + 1);
    }
    t.sent = 1;
    s.rscOffered++;
    sendUi(s, proto::type::ResourceData, proto::encodeResourceOffer(o));
    return o.packetTotal > 1;
}

// The next packet of a file; false when it was the last, or the file could not be read.
bool Game::sendPacket(Session& s, Session::Transfer& t) {
    const size_t size = size_t(t.size()), at = size_t(t.sent - 1) * kPacket, n = std::min(kPacket, size - at);
    Bytes b;
    b.reserve(proto::kResourceDataHeaderLen + n);
    put32(b, t.id());
    put32(b, 0xffffffffu);
    put32(b, t.sent);
    put32(b, proto::resourcePacketTotal(size));
    put32(b, uint32_t(at));
    const size_t head = b.size();
    b.resize(head + n);
    if (!(t.bundle ? t.bundle->read(at, &b[head], n) : t.file.read(at, &b[head], n))) {
        log("resource " + std::to_string(t.id()) + " could not be read");
        return false;
    }
    if (t.ciphered) t.cipher.encode(&b[head], n);
    if (t.file.record) rsc_->dropResident(*t.file.record);
    t.sent++;
    s.rscFrames++;
    sendFrame(s, proto::type::ResourceData, b);
    return at + n < size;
}

void Game::handleResourceRequest(Session& s, const Bytes& body) {
    if (body.size() < 9 || rd32(body, 4) != 0xffffffffu || s.rscRefused) return;
    const uint32_t id = rd32(body, 0), next = body.size() >= 13 ? rd32(body, 9) : 0;
    const uint8_t what = body[8];
    if (what > 2) return;
    // A bundle has no id before it is made.
    const auto is = [&](const Session::Transfer& t) {
        return (!t.bundle || t.bundle->state == Bundle::Ready) && t.id() == id;
    };
    const auto active = std::find_if(s.rscActive.begin(), s.rscActive.end(), is);
    const auto waiting = std::find_if(s.rscWaiting.begin(), s.rscWaiting.end(), is);
    if (what) {
        if (active != s.rscActive.end())
            s.rscActive.erase(active);
        else if (waiting != s.rscWaiting.end())
            unqueue(s, waiting);
        return offerNext(s);
    }
    if (active != s.rscActive.end()) return;  // its packets are on their way
    Session::Transfer t;
    if (waiting != s.rscWaiting.end()) {
        if (waiting->sent > next) return;
        t = unqueue(s, waiting);
    } else {
        if (next) return;  // sent already, or never known
        if (!fileById(id, t.file)) {
            proto::ResourceOffer none;
            none.resId = id;
            none.packetTotal = 1;
            none.found = 0;
            return sendFrame(s, proto::type::ResourceData, proto::encodeResourceOffer(none));
        }
    }
    s.rscRequests++;
    if (t.sent || sendOffer(s, t))
        s.rscActive.push_back(std::move(t));
    else
        offerNext(s);
}

// Sends the files the clients asked for as their connections drain: queued whole, a large one would overrun the
// connection's limit and the client would be dropped as too slow.
void Game::sendFiles(const std::vector<Session*>& live) {
    constexpr size_t kRoom = 512u << 10;  // keep this much queued; more only delays the frames behind it
    constexpr auto kSpend = std::chrono::milliseconds(4);
    if (!server_ || live.empty()) return;
    const auto until = Clock::now() + kSpend;
    const size_t first = ++filesTurn_ % live.size();
    for (size_t i = 0; i < live.size(); i++) {
        Session& s = *live[(first + i) % live.size()];
        s.rscNow = 0;
        if (s.ended || s.phase != Session::Phase::Live) continue;
        offerNext(s);
        while (!s.rscActive.empty() && server_->queuedBytes(s.id) < kRoom) {
            if (Clock::now() >= until) return;
            Session::Transfer t = std::move(s.rscActive.front());  // each in turn, a packet at a time
            s.rscActive.pop_front();
            if (sendPacket(s, t)) s.rscActive.push_back(std::move(t));
            offerNext(s);
        }
    }
}

}  // namespace within::game
