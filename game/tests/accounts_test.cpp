#include <string>
#include <vector>
#include "daemon.h"
#include "net/tests/client.h"
#include "net/tests/testutil.h"

using namespace within::net;

namespace {
enum class Is { Challenged, Guest, Named };

void joins(const std::vector<std::string>& server, const std::vector<std::string>& options, const char* from, Is want) {
    std::vector<std::string> args = server;
    args.insert(args.end(), options.begin(), options.end());
    std::string shown = from;
    for (const std::string& o : options) shown += " " + o;
    Daemon d;
    const std::string mark = "listening on 127.0.0.1:";
    CHECK_MSG(d.start(args) && d.waitLog("hello is up") && d.waitLog(mark), d.log);
    const size_t at = d.log.find(mark);
    if (at == std::string::npos) return;
    tu::Client c;
    CHECK(c.connectFrom(uint16_t(std::atoi(d.log.c_str() + at + mark.size())), from));
    CHECK(c.login(tu::acctCred(), false));
    uint16_t type = 0;
    Bytes body;
    CHECK_MSG(c.recvPlain(type, body), shown + "\n" + d.log);
    CHECK_MSG((type == 0x001c) == (want == Is::Challenged), shown + "\n" + d.log);
    CHECK_MSG(d.waitLog(want == Is::Challenged ? "withintestacct challenged for hub certification"
                        : want == Is::Named    ? "loopback account withintestacct"
                                               : "account not verified; guest"),
              shown + "\n" + d.log);
    ::close(c.fd);
    c.fd = -1;
    d.stop();
}
}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: accounts_test WITHIN_D WORLD.dmb\n");
        return 2;
    }
    const std::vector<std::string> server = {argv[1], argv[2], "0", "-ip", "127.0.0.1", "-no-export-net", "-verbose"};
    joins(server, {}, "127.0.0.2", Is::Challenged);
    joins(server, {"-hub-verify"}, "127.0.0.2", Is::Challenged);
    joins(server, {"-no-hub-verify"}, "127.0.0.2", Is::Guest);
    joins(server, {"-no-hub-verify", "-hub-verify"}, "127.0.0.2", Is::Challenged);
    joins(server, {}, "127.0.0.1", Is::Named);
    joins(server, {"-no-hub-verify"}, "127.0.0.1", Is::Named);
    return tu::finish("accounts_test");
}
