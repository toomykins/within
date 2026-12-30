#pragma once
#include <map>
#include <mutex>
#include <string>
#include "vm/netengine.h"

namespace within::game {

class MemberPages final : public vm::NetEngine {
public:
    explicit MemberPages(vm::NetEngine* next) : next_(next) {}  // null: nothing goes on
    ~MemberPages() override;

    // A player the link named, and the day their account was made, counted from 1970-01-01; 0: not known. For any thread.
    void add(const std::string& key, uint32_t createdDay);

    uint32_t start(const vm::NetRequest& req) override;
    bool poll(uint32_t id, vm::NetReply& out) override;
    void cancel(uint32_t id) override;

private:
    struct Member {
        std::string key;
        uint32_t createdDay = 0;
    };
    vm::NetReply answer(const std::string& ckey);

    vm::NetEngine* next_;
    std::mutex mutex_;
    std::map<std::string, Member> members_;  // by ckey
    std::map<uint32_t, vm::NetReply> ready_;
    uint32_t seq_ = 0;
    std::string dir_;  // of the pages, which the world gets as files
};

bool asksByondAboutLinked(const std::string& url, std::string& ckey);

}  // namespace within::game
