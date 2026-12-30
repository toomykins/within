// The network behind world.Export. The engine libraries link no TLS or socket code, so the host plugs one in
// (Interp::net); within/netclient is the implementation. A request runs off the game thread: start() returns at
// once, poll() is asked each scheduler step, and the sleeping proc resumes on the game thread when it is done.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace within::vm {

struct NetRequest {
    bool topic = false;
    std::string url;    // http: the whole address, scheme included
    std::string host;   // topic
    uint16_t port = 0;  // topic
    std::string query;  // topic: what world.Topic receives as `T`
};

struct NetReply {
    enum Kind { Failed, Http, TopicNull, TopicText, TopicNum } kind = Failed;
    // Http: one block per response, the redirects first, the answer last. Each holds the header lines in wire order.
    std::vector<std::vector<std::pair<std::string, std::string>>> hops;
    int status = 0;
    std::string bodyPath;  // the body on disk; empty when the answer had none
    std::string text;      // TopicText
    double num = 0;        // TopicNum
};

class NetEngine {
public:
    virtual ~NetEngine() = default;
    // 0 when the request cannot be started; the caller answers as for a failed fetch.
    virtual uint32_t start(const NetRequest& req) = 0;
    // True once the request has finished, filling `out`; the id is spent then.
    virtual bool poll(uint32_t id, NetReply& out) = 0;
    // The caller stopped waiting.
    virtual void cancel(uint32_t id) = 0;
};

}  // namespace within::vm
