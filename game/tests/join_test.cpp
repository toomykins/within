// Starts the server on a small world, joins it as a guest and plays a few frames.
//   join_test WITHIN_D WORLD.dmb
#include <algorithm>
#include <set>
#include <string>
#include "daemon.h"
#include "net/tests/client.h"
#include "net/tests/testutil.h"

using namespace within::net;

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: join_test WITHIN_D WORLD.dmb\n");
        return 2;
    }
    Daemon d;
    CHECK(d.start(
        {argv[1], "-dmb", argv[2], "-addr", "127.0.0.1", "-port", "0", "-ultrasafe", "-no-export-net", "-once"}));
    const std::string mark = "listening on 127.0.0.1:";
    CHECK(d.waitLog(mark) && d.waitLog("\n"));
    CHECK(d.waitLog("hello is up"));
    size_t at = d.log.find(mark);
    int port = at == std::string::npos ? 0 : std::atoi(d.log.c_str() + at + mark.size());
    CHECK(port > 0);
    if (port > 0) {
        tu::Client c;
        CHECK(c.connect(uint16_t(port)));
        CHECK(c.login(tu::guestLoginBlob()));
        // The world's greeting and its map arrive, each frame deciphering under the login key.
        std::set<uint16_t> seen;
        const std::string hi = "Welcome to hello.";
        bool greeted = false;
        for (int i = 0; i < 200 && !greeted; i++) {
            uint16_t type;
            Bytes body;
            if (!c.recvPlain(type, body)) break;
            seen.insert(type);
            greeted = std::search(body.begin(), body.end(), hi.begin(), hi.end()) != body.end();
        }
        CHECK(greeted);
        CHECK(seen.size() > 3);
        CHECK(d.waitLog("login"));
        ::close(c.fd);
        c.fd = -1;
        CHECK(d.waitLog("logout"));
    }
    int st = port > 0 ? d.wait() : d.stop();  // -once: the server ends with its last player
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0);
    if (tu::failures()) std::fprintf(stderr, "--- server output\n%s\n", d.log.c_str());
    return tu::finish("join_test");
}
