#include "memberpages.h"
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
#include "net/tests/testutil.h"

using namespace within;

namespace {

struct Network : vm::NetEngine {
    std::vector<std::string> sent, cancelled;
    uint32_t start(const vm::NetRequest& r) override {
        sent.push_back(r.topic ? r.host : r.url);
        return uint32_t(sent.size());
    }
    bool poll(uint32_t id, vm::NetReply& out) override {
        out = {};
        out.kind = vm::NetReply::TopicNum;
        out.num = id;
        return true;
    }
    void cancel(uint32_t id) override { cancelled.push_back(std::to_string(id)); }
};

vm::NetRequest http(const std::string& url) {
    vm::NetRequest r;
    r.url = url;
    return r;
}

std::string read(const std::string& path) {
    std::ifstream f(path);
    return {std::istreambuf_iterator<char>(f), {}};
}

const std::string kBob = "general\n\tkey = \"Bob_x@ss14\"\n\tckey = \"bobx@ss14\"\n\tjoined = \"2024-02-29\"\n";

}  // namespace

int main() {
    std::string file;
    {
        Network net;
        game::MemberPages pages(&net);
        pages.add("Bob_x@ss14", 19782);
        pages.add("New@ss14", 0);
        pages.add("Odd@ss14", 4000000000u);
        vm::NetReply r;
        for (const char* url :
             {"http://www.byond.com/members/Bob_x@ss14?format=text", "http://byond.com/members/bobx@ss14",
              "HTTPS://WWW.BYOND.COM:443/Members/BOB_X%40ss14/?format=text", "http://byond.com./members/bobx@ss14#a"}) {
            const uint32_t id = pages.start(http(url));
            CHECK_MSG(id && pages.poll(id, r) && r.kind == vm::NetReply::Http && r.status == 200, url);
            CHECK_MSG(read(r.bodyPath) == kBob, read(r.bodyPath));
        }
        file = r.bodyPath;
        // Nothing is known: as a host that does not answer
        for (const char* url :
             {"http://byond.com/members/new@ss14?format=text", "http://byond.com/members/odd@ss14",
              "http://byond.com/members/other@ss14", "http://hub.byond.com/x?key=Bob_x@ss14",
              "http://byond.com/?bob%40ss14", "http://byond.com/members/@", "http://byond.com/members/..@/../x"}) {
            const uint32_t id = pages.start(http(url));
            CHECK_MSG(id && pages.poll(id, r) && r.kind == vm::NetReply::Failed, url);
        }
        CHECK(net.sent.empty());
        pages.cancel(pages.start(http("http://byond.com/members/bobx@ss14")));
        CHECK(net.cancelled.empty());

        const std::vector<std::string> others = {"http://www.byond.com/members/Someone?format=text",
                                                 "http://byond.com",
                                                 "http://notbyond.com/members/bobx@ss14",
                                                 "http://byond.com.example/members/bobx@ss14",
                                                 "http://example.com/bobx@ss14",
                                                 "http://byond.com@example.com/members/bobx@ss14",
                                                 "http://bobx@byond.com/members/someone",
                                                 "http://byond.com/100%"};
        for (const std::string& url : others) CHECK_MSG(pages.start(http(url)) == net.sent.size(), url);
        CHECK(net.sent == others);
        CHECK(pages.poll(3, r) && r.kind == vm::NetReply::TopicNum && r.num == 3);
        pages.cancel(4);
        CHECK(net.cancelled == std::vector<std::string>{"4"});
        vm::NetRequest topic;
        topic.topic = true;
        topic.host = "byond.com";
        topic.query = "bobx@ss14";
        CHECK(pages.start(topic) == net.sent.size() && net.sent.back() == "byond.com");
    }
    CHECK_MSG(!file.empty() && !std::filesystem::exists(file), "the pages are gone with the server");
    {
        game::MemberPages alone(nullptr);
        CHECK(alone.start(http("http://example.com")) == 0);
        alone.add("Bob_x@ss14", 19782);
        vm::NetReply r;
        CHECK(alone.poll(alone.start(http("http://byond.com/members/bobx@ss14")), r) && read(r.bodyPath) == kBob);
    }
    return tu::finish("memberpages_test");
}
