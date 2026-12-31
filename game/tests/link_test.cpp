// The trusted link: who may say who a player is, and what becomes of the others.
//   link_test WITHIN_D LINKED.dmb
#include <sys/stat.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include "daemon.h"
#include "net/link.h"
#include "net/tests/client.h"
#include "net/tests/testutil.h"

using namespace within::net;
namespace fs = std::filesystem;

namespace {

const std::string kSecret = "a secret of more than 32 characters, for this test";

struct Server : Daemon {
    int port = 0;
    bool up(std::vector<std::string> args, const std::vector<std::pair<std::string, std::string>>& env = {}) {
        for (const char* a : {"-listen", "127.0.0.1:0", "-trusted", "-no-export-net"}) args.push_back(a);
        const std::string mark = "listening on 127.0.0.1:";
        if (!start(args, env) || !waitLog(mark) || !waitLog("linked is up")) return false;
        port = std::atoi(log.c_str() + log.find(mark) + mark.size());
        return port > 0;
    }
    // Whether it prints `what` after the first `mark` characters.
    bool says(const std::string& what, size_t mark) {
        for (int i = 0; i < 100 && log.find(what, mark) == std::string::npos; i++) more(20);
        return log.find(what, mark) != std::string::npos;
    }
    void more(int ms) { waitLog("nothing says this", ms); }
    size_t count(const std::string& what) const {
        size_t n = 0;
        for (size_t at = 0; (at = log.find(what, at)) != std::string::npos; at += what.size()) n++;
        return n;
    }
};

// A linked login whose parts a test can spoil. The proof fits them unless `proof` is false.
struct Try {
    std::string name = "Bob@ss14", address = "203.0.113.7";
    uint32_t id = 4242, created = 0;
    std::string secret = kSecret;
    Bytes guest = tu::guestLoginBlob();
    Bytes operator()(const Bytes& nonce) const {
        return writeLinkedLogin(secret, nonce, {name, address, id, created, guest});
    }
};

using Credential = std::function<Bytes(const Bytes&)>;

// Joins and says what came of it: "in" when the world's frames arrive, else the host's words.
std::string join(tu::Client& c, Server& d, const Credential& cred, const char* from = "127.0.0.1") {
    if (!c.connectFrom(uint16_t(d.port), from) || !c.login(cred)) return "no login";
    std::string said;
    uint16_t type;
    Bytes body;
    while (c.recvPlain(type, body)) {
        if (type == kMsgHostMessage)
            said.assign(body.begin(), body.end() - (!body.empty() && !body.back()));
        else if (type == kMsgConnect)
            return body == Bytes({10, 0}) ? "denied: " + said : "ended";
        else
            return "in";
    }
    return "closed";
}

std::string attempt(Server& d, const Credential& cred) {
    tu::Client c;
    return join(c, d, cred);
}

// As the server writes it: the length in a byte, then the bytes.
Bytes field(const std::string& s, size_t n) {
    Bytes b{uint8_t(n)};
    b.insert(b.end(), s.begin(), s.end());
    return b;
}

// A body of any shape with a proof that is right for it.
Credential proven(Bytes body) {
    return [body](const Bytes& nonce) {
        const std::string magic("within link 2\0\0\0", 16);
        Bytes m(magic.begin(), magic.end()), out = m;
        put32le(m, uint32_t(nonce.size()));
        m.insert(m.end(), nonce.begin(), nonce.end());
        m.insert(m.end(), body.begin(), body.end());
        const Bytes proof = hmacSha256(kSecret, m);
        out.insert(out.end(), proof.begin(), proof.end());
        out.insert(out.end(), body.begin(), body.end());
        return out;
    };
}

const std::string kNo = "denied: This server does not accept logins from this bridge. Its log says why.";

void believed(Server& d) {
    {
        tu::Client c;
        CHECK(join(c, d, Try{}) == "in");
        CHECK(d.waitLog("asked about Bob@ss14|203.0.113.7|4242|seeker."));
        CHECK(d.waitLog("in: Bob@ss14|bob@ss14|203.0.113.7|4242|seeker."));
    }
    {  // A bridge on another machine: its players are not the hub's to certify.
        tu::Client c;
        CHECK_MSG(join(c, d, Try{.name = "Far@ss14"}, "127.0.0.2") == "in", d.log);
        CHECK(d.waitLog("in: Far@ss14|far@ss14|203.0.113.7|4242|"));
        CHECK(d.count("challenged for hub certification") == 0);
    }
    struct {
        Try who;
        const char* in;
    } const cases[] = {
        {{.name = "A_b-c.D@ss14", .address = "2001:DB8:0:0::1", .id = 4294967295u},
         "A_b-c.D@ss14|abcd@ss14|2001:db8::1|4294967295|"},
        {{.name = "Mapped@ss14", .address = "::ffff:198.51.100.4", .id = 0}, "Mapped@ss14|mapped@ss14|198.51.100.4||"},
        {{.name = std::string(59, 'x') + "@ss14"}, "x@ss14|203.0.113.7|4242|"},
    };
    for (const auto& t : cases) {
        tu::Client c;
        CHECK_MSG(join(c, d, t.who) == "in", t.who.name);
        CHECK_MSG(d.waitLog(t.in), t.who.name + "\n" + d.log);
    }
    CHECK_MSG(attempt(d, Try{.name = "Banned@ss14"}) == "denied: Banned by host: not you\n", d.log);
    CHECK(d.waitLog("asked about Banned@ss14|"));
    CHECK(attempt(d, Try{.name = "Banned@ss14", .address = "127.0.0.1"}) == "denied: Banned by host: not you\n");
    CHECK(d.count("in: Banned") == 0);
}

void aged(Server& d) {
    CHECK(attempt(d, Try{.name = "Aged@ss14", .created = 19723}) == "in");
    CHECK_MSG(d.waitLog("tg: 2024-01-01 Aged@ss14, vg: 2024-01-01."), d.log);
    CHECK(attempt(d, Try{.name = "Aged@else"}) == "in");
    CHECK_MSG(d.waitLog("tg: unknown, vg: unknown."), d.log);
}

void refused(Server& d) {
    const size_t before = d.count("in: ");
    const Bytes good = Try{}(Bytes(20, 7));
    struct {
        const char *what, *why;
        Credential cred;
    } const cases[] = {
        {"another secret", "wrong proof", Try{.secret = std::string(40, 'x')}},
        {"an empty secret", "wrong proof", Try{.secret = ""}},
        {"another nonce", "wrong proof", [&](const Bytes&) { return good; }},
        {"a changed name", "wrong proof",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             b[49] ^= 1;
             return b;
         }},
        {"a changed address", "wrong proof",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             b[16 + 32 + 1 + 8 + 1] ^= 1;
             return b;
         }},
        {"a changed computer id", "wrong proof",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             b[16 + 32 + 1 + 8 + 1 + 11] ^= 1;
             return b;
         }},
        {"a changed day", "wrong proof",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             b[16 + 32 + 1 + 8 + 1 + 11 + 4] ^= 1;
             return b;
         }},
        {"another version of the link", "of another version",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             b[12]--;
             return b;
         }},
        {"a changed proof", "wrong proof",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             b[16] ^= 0x80;
             return b;
         }},
        {"a name from the end of a false server's nonce", "wrong proof",
         [](const Bytes& n) {
             Bytes name = field("Boss@ss14", 9), address = field("203.0.113.1", 11), longer = n;
             name.insert(name.end(), address.begin(), address.end());
             name.insert(name.end(), 8, 1);
             longer.insert(longer.end(), name.begin(), name.end());
             Bytes b = Try{}(longer);
             b.insert(b.begin() + 16 + 32, name.begin(), name.end());
             return b;
         }},
        {"no proof", "wrong proof",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             std::fill(b.begin() + 16, b.begin() + 48, 0);
             return b;
         }},
        {"half a proof", "wrong length",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             b.resize(30);
             return b;
         }},
        {"nothing after the magic", "wrong length",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             b.resize(16);
             return b;
         }},
        {"something added", "wrong proof",
         [](const Bytes& n) {
             Bytes b = Try{}(n);
             b.push_back(0);
             return b;
         }},
        {"too much", "wrong length", Try{.guest = Bytes(4000, 1)}},
        {"no realm", "a name it may not give", Try{.name = "Bob"}},
        {"a guest's name", "a name it may not give", Try{.name = "Guest-123"}},
        {"nobody at a realm", "a name it may not give", Try{.name = "@ss14"}},
        {"no letters", "a name it may not give", Try{.name = "_-.@ss14"}},
        {"an empty realm", "a name it may not give", Try{.name = "Bob@"}},
        {"two realms", "a name it may not give", Try{.name = "Bob@ss14@ss14"}},
        {"a space", "a name it may not give", Try{.name = "Bob B@ss14"}},
        {"a new line", "a name it may not give", Try{.name = "Bob\n@ss14"}},
        {"a zero byte", "a name it may not give", Try{.name = std::string("Bob\0x@ss14", 10)}},
        {"markup", "a name it may not give", Try{.name = "<b>Bob</b>@ss14"}},
        {"a path", "a name it may not give", Try{.name = "../Bob@ss14"}},
        {"letters of another script", "a name it may not give",
         Try{.name = "B\xc3\xb6"
                     "b@ss14"}},
        {"65 characters", "a name it may not give", Try{.name = std::string(60, 'x') + "@ss14"}},
        {"255 characters", "a name it may not give", Try{.name = std::string(250, 'x') + "@ss14"}},
        {"no address", "no address", Try{.address = ""}},
        {"a host name", "no address", Try{.address = "localhost"}},
        {"a scoped address", "no address", Try{.address = "fe80::1%eth0"}},
        {"an address and more", "no address", Try{.address = "203.0.113.7 "}},
        {"a number for an address", "no address", Try{.address = "3405803783"}},
        {"neither a name nor a guest", "neither", Try{.name = "", .guest = {}}},
        {"no name and no guest's credential", "neither", Try{.name = "", .guest = Bytes(47, 9)}},
        {"an empty body", "cut short", proven({})},
        {"a name longer than the body", "cut short", proven(field("Bob@ss14", 200))},
        {"an address longer than the body", "cut short", proven([] {
             Bytes b = field("Bob@ss14", 8);
             b.push_back(90);
             return b;
         }())},
        {"no computer id", "cut short", proven([] {
             Bytes b = field("Bob@ss14", 8), a = field("203.0.113.7", 11);
             b.insert(b.end(), a.begin(), a.end());
             return b;
         }())},
    };
    for (const auto& t : cases) {
        const size_t mark = d.log.size();
        const std::string got = attempt(d, t.cred);
        CHECK_MSG(got == kNo, std::string(t.what) + ": " + got);
        CHECK_MSG(d.says(t.why, mark), std::string(t.what) + "\n" + d.log.substr(mark));
    }
    d.more(300);
    CHECK_MSG(d.count("in: ") == before, d.log);
    CHECK_MSG(d.log.find(kSecret) == std::string::npos, "the secret is in the log");
}

// What proved one login proves no other: neither on a new connection, nor on the same one after a reboot.
void replayed(Server& d) {
    Bytes sent;
    tu::Client c;
    const auto keep = [&](const Bytes& nonce) { return sent = Try{.name = "Reboot@ss14"}(nonce); };
    CHECK(join(c, d, keep) == "in");
    CHECK(d.waitLog("in: Reboot@ss14|"));
    CHECK(attempt(d, [&](const Bytes&) { return sent; }) == kNo);
    uint16_t type = 0;
    Bytes body;
    while (type != kMsgReboot && c.recvPlain(type, body)) {}
    CHECK(type == kMsgReboot);
    CHECK(c.loginAgain(Try{.name = "Reboot@ss14"}));
    bool in = false;
    while (!in && c.recvPlain(type, body) && type != kMsgConnect) in = type != kMsgHandshake;
    CHECK(in);
    CHECK_MSG(d.waitLog("\nlinked is up") && d.count("in: Reboot@ss14|") <= 2, d.log);
    for (int i = 0; i < 50 && d.count("in: Reboot@ss14|") < 2; i++) d.more(100);
    CHECK_MSG(d.count("in: Reboot@ss14|reboot@ss14|203.0.113.7|4242|") == 2, d.log);
}

void replayedOnTheSame(Server& d, const fs::path& dir) {
    fs::remove(dir / "rebooted");
    Bytes sent;
    tu::Client c;
    CHECK(join(c, d, [&](const Bytes& nonce) { return sent = Try{.name = "Reboot@ss14"}(nonce); }) == "in");
    uint16_t type = 0;
    Bytes body;
    while (type != kMsgReboot && c.recvPlain(type, body)) {}
    CHECK(type == kMsgReboot);
    CHECK(c.loginAgain([&](const Bytes&) { return sent; }));
    std::string said;
    while (c.recvPlain(type, body) && type != kMsgConnect)
        if (type == kMsgHostMessage) said.assign(body.begin(), body.end() - 1);
    CHECK_MSG("denied: " + said == kNo, said);
}

// Of two connections of one player that wait for world.IsBanned() the later one stays.
void twice(Server& d) {
    tu::Client first, second;
    CHECK(first.connect(uint16_t(d.port)) && first.login(Try{.name = "Patient@ss14"}));
    CHECK(d.waitLog("asked about Patient@ss14|"));
    CHECK(join(second, d, Try{.name = "Patient@ss14", .address = "203.0.113.8"}) == "in");
    uint16_t type = 0;
    Bytes body;
    CHECK(first.recvPlain(type, body) && type == kMsgConnect && body == Bytes({3, 0}));
    CHECK(d.waitLog("in: Patient@ss14|patient@ss14|203.0.113.8|"));
    CHECK(d.count("in: Patient@ss14|") == 1);
}

// A guest keeps the number of their own credential, with the link and without it, and brings only the address.
void guests(Server& d) {
    std::string name;
    {
        tu::Client c;
        CHECK(join(c, d, [](const Bytes&) { return tu::guestLoginBlob(); }) == "in");
        CHECK(d.waitLog("in: Guest-"));
        const size_t at = d.log.rfind("in: Guest-") + 4;
        CHECK(d.waitLog("|seeker."));
        name = d.log.substr(at, d.log.find('|', at) - at);
        CHECK_MSG(d.log.find("in: " + name + "|guest" + name.substr(6) + "|127.0.0.1|") != std::string::npos, d.log);
    }
    tu::Client c;
    CHECK(join(c, d, Try{.name = "", .address = "198.51.100.9", .id = 1}) == "in");
    CHECK_MSG(d.waitLog("in: " + name + "|guest" + name.substr(6) + "|198.51.100.9|"), d.log);
    CHECK_MSG(d.log.find("|198.51.100.9|1|") == std::string::npos, "a guest's computer id is their own");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: link_test WITHIN_D LINKED.dmb\n");
        return 2;
    }
    const fs::path tmp = fs::temp_directory_path() / ("within_link_test_" + std::to_string(::getpid()));
    fs::create_directories(tmp / "world");
    const std::string world = (tmp / "world" / "linked.dmb").string(), secret = (tmp / "secret").string();
    fs::copy_file(argv[2], world);
    std::ofstream(secret) << kSecret << "\n";
    ::chmod(secret.c_str(), 0600);
    {
        Server d;
        CHECK_MSG(d.up({argv[1], "-dmb", world, "-bridge-secret", secret, "-verbose"}), d.log);
        if (d.port > 0) {
            believed(d);
            aged(d);
            refused(d);
            twice(d);
            guests(d);
            replayed(d);
            replayedOnTheSame(d, tmp / "world");
        }
        if (tu::failures()) std::fprintf(stderr, "--- server output\n%s\n", d.log.c_str());
        d.stop();
    }
    {  // The same from the environment, where the world does not find it.
        Server d;
        CHECK_MSG(d.up({argv[1], "-dmb", world}, {{"WITHIN_BRIDGE_SECRET", kSecret}}), d.log);
        CHECK(d.port > 0 && attempt(d, Try{}) == "in");
        std::ifstream f("/proc/" + std::to_string(d.pid) + "/environ");
        const std::string env((std::istreambuf_iterator<char>(f)), {});
        CHECK(!env.empty() && env.find(kSecret) == std::string::npos);
        d.stop();
    }
    {  // Without a secret nobody is believed, and nobody becomes a guest for it.
        Server d;
        CHECK_MSG(d.up({argv[1], "-dmb", world}), d.log);
        CHECK(d.port > 0 && attempt(d, Try{}) == kNo);
        CHECK(d.waitLog("this server has no link secret"));
        CHECK(d.port > 0 && attempt(d, Try{.secret = ""}) == kNo);
        CHECK(d.port > 0 && attempt(d, [](const Bytes&) { return tu::guestLoginBlob(); }) == "in");
        d.stop();
    }
    fs::remove_all(tmp);
    return tu::finish("link_test");
}
