// World topics: a peer that sends a 0x0083 packet on a fresh connection is asking /world/Topic a question. The query
// waits in topicQ_ and runs after the tick's sleepers, where a player's frames run; the reply is a bare 0x0083 frame.
#include <bit>
#include <cstring>

#include "game.h"

namespace within::game {

namespace {
constexpr size_t kTopicQueueMax = 256;  // queued queries across every connection
constexpr int kTopicsPerTick = 16;

// A null reply is one 0x00 byte, a number 0x2a and a float32, a text 0x06 and the bytes and a NUL. Every other
// value (a list, an object, a type) answers as null.
Bytes encodeReply(const Value& v) {
    Bytes b;
    if (v.isNumber()) {
        uint32_t u = std::bit_cast<uint32_t>(v.num());
        b = {0x2a, uint8_t(u), uint8_t(u >> 8), uint8_t(u >> 16), uint8_t(u >> 24)};
    } else if (v.isString()) {
        std::string_view t = v.str()->view();
        b.push_back(0x06);
        b.insert(b.end(), t.begin(), t.end());
        b.push_back(0);
    } else {
        b.push_back(0);
    }
    return b;
}
}  // namespace

void Game::queueTopic(net::Event& e) {
    if (topicQ_.size() >= kTopicQueueMax) {
        server_->close(e.id);
        return;
    }
    topicQ_.push_back(std::move(e));
}

void Game::runTopics() {
    if (!booted_) return;
    for (int n = 0; n < kTopicsPerTick && !topicQ_.empty(); n++) {
        net::Event e = std::move(topicQ_.front());
        topicQ_.pop_front();
        runTopic(e);
    }
}

void Game::runTopic(const net::Event& e) {
    vm::Interp& in = *interp_;
    vm::ProcInfo* p = nullptr;
    int wt = in.prog.typeByPath("/world");
    if (const DmString* nm = heap_.strings().find("Topic"))
        if (wt >= 0) p = in.prog.findProc(wt, nm);
    net::ConnId id = e.id;
    if (!p || !p->d) {
        server_->sendTopic(id, encodeReply(Value()));
        return;
    }
    // Addr is the peer's IP, with ":N" when the header's u32 is not zero. An odd flag byte reads as an empty query.
    std::string addr = e.peer.substr(0, e.peer.rfind(':'));
    if (e.topicAddr) addr += ":" + std::to_string(e.topicAddr);
    std::string query = e.topicFlags & 1 ? std::string() : e.query;
    if (!query.empty() && query[0] == '?') query.erase(0, 1);
    in.lastSlept = nullptr;
    Value out = in.callFromNative(p, in.world(), {in.str(query), in.str(addr), Value(), Value()});
    if (in.lastSlept && !in.lastSlept->finished) {
        in.onFinish(in.lastSlept, [this, id](Value r) {
            if (server_) server_->sendTopic(id, encodeReply(r));
        });
        in.lastSlept = nullptr;
        return;
    }
    server_->sendTopic(id, encodeReply(out));
}

}  // namespace within::game
