// Loopback tests of the nonblocking server with a hand-rolled blocking client: handshake, login,
// both directions of framing, bad input, and the slow-client guarantee.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>
#include "../server.h"
#include "client.h"
#include "testutil.h"

using namespace within::net;
using tu::Client;
using tu::guestLoginBlob;
using Clock = std::chrono::steady_clock;

namespace {

bool waitEvents(Server& s, std::vector<Event>& evs, size_t want, int ms = 3000) {
    auto end = Clock::now() + std::chrono::milliseconds(ms);
    while (Clock::now() < end) {
        s.poll(evs);
        if (evs.size() >= want) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

Server* mk(ServerConfig cfg) {
    auto* s = new Server(std::move(cfg));
    std::string err;
    if (!s->listen(err)) {
        std::fprintf(stderr, "listen: %s\n", err.c_str());
        std::exit(2);
    }
    s->start();
    return s;
}

void happyPath() {
    ServerConfig cfg;
    cfg.bindAddr = "127.0.0.1";
    std::unique_ptr<Server> s(mk(cfg));
    Client c;
    CHECK(c.connect(s->port()));
    CHECK(c.login(guestLoginBlob()));
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, 1));
    if (ev.empty()) return;
    CHECK(ev[0].kind == Event::Kind::Connected && ev[0].guest);
    CHECK(ev[0].computerId == 3327686092u);
    CHECK(ev[0].key == c.key);
    LoginBlob lb;
    CHECK(parseLoginBlob(encryptBody(guestLoginBlob(), c.key), c.key, lb));
    uint32_t sid;
    lb.stableId(sid);
    CHECK(ev[0].ckey == "Guest-" + std::to_string(sid));  // stable across reconnects

    // server -> client
    Bytes msg = {1, 2, 3, 4, 5};
    CHECK(s->send(ev[0].id, 0x0027, msg));
    uint16_t ty;
    Bytes pl;
    CHECK(c.recvPlain(ty, pl) && ty == 0x27 && pl == msg);
    // a >64 KiB frame crosses the 0xa0 escape
    Bytes big(100000);
    for (size_t i = 0; i < big.size(); i++) big[i] = uint8_t(i * 31);
    CHECK(s->send(ev[0].id, 0x009f, big));
    CHECK(c.recvPlain(ty, pl) && ty == 0x9f && pl == big);

    // client -> server, including a corrupt checksum (dropped) between two good frames
    c.sendC2S(0x0002, {0, 0, 4, 0, 0, 0xff, 0xff, 0, 0, 0});
    c.sendC2S(0x0002, {9, 9}, true);
    c.sendC2S(0x00b7, {});
    std::vector<Event> in;
    CHECK(waitEvents(*s, in, 2));
    CHECK(in.size() == 2 && in[0].kind == Event::Kind::Frame && in[0].type == 2 && in[0].body.size() == 10);
    CHECK(in.size() == 2 && in[1].type == 0xb7 && in[1].body.empty());
    CHECK(s->stats().badChecksum == 1);

    // disconnect surfaces as an event
    ::close(c.fd);
    c.fd = -1;
    std::vector<Event> dis;
    CHECK(waitEvents(*s, dis, 1));
    CHECK(!dis.empty() && dis[0].kind == Event::Kind::Disconnected);
    CHECK(!s->send(ev[0].id, 0x27, msg));
}

void handshakeErrors() {
    ServerConfig cfg;
    cfg.bindAddr = "127.0.0.1";
    cfg.handshakeTimeoutMs = 300;
    std::unique_ptr<Server> s(mk(cfg));
    {  // silence -> timeout
        Client c;
        CHECK(c.connect(s->port()));
        char b;
        timeval tv{3, 0};
        ::setsockopt(c.fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        CHECK(::recv(c.fd, &b, 1, 0) == 0);  // server closed us
    }
    {  // wrong first frame
        Client c;
        CHECK(c.connect(s->port()));
        Bytes w;
        appendFrame(w, 0x0042, Bytes{1, 2});
        c.sendRaw(w);
        char b;
        CHECK(::recv(c.fd, &b, 1, 0) == 0);
    }
    {  // a 16 MiB claim before login is a framing error, not an allocation
        Client c;
        CHECK(c.connect(s->port()));
        Bytes w = {0x00, 0xa0, 0x00, 0x06, 0x00, 0x01, 0x00, 0xff, 0xff, 0xff};
        c.sendRaw(w);
        char b;
        CHECK(::recv(c.fd, &b, 1, 0) == 0);
    }
    {  // an account's credential: a guest, not refused
        Client c;
        CHECK(c.connect(s->port()));
        Bytes cred(60, 0x41);
        CHECK(c.login(cred, false));
        std::vector<Event> ev;
        CHECK(waitEvents(*s, ev, 1));
        CHECK(!ev.empty() && ev[0].guest && ev[0].ckey.rfind("Guest-", 0) == 0);
    }
    CHECK(s->stats().handshakeFailed >= 2 && s->stats().framingErrors >= 1);
}

// A client that connects, logs in and then never reads. The game thread must not block: every send()
// returns quickly, memory stays bounded, and the client is dropped once its queue passes the cap.
void slowClient() {
    ServerConfig cfg;
    cfg.bindAddr = "127.0.0.1";
    cfg.maxOutBytes = 2u << 20;
    std::unique_ptr<Server> s(mk(cfg));
    Client c;
    CHECK(c.connect(s->port()));
    int small = 4096;
    ::setsockopt(c.fd, SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
    CHECK(c.login(guestLoginBlob()));
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, 1));
    if (ev.empty()) return;
    Bytes chunk(32 * 1024, 0x5a);
    double worstMs = 0;
    int sent = 0;
    bool dropped = false;
    auto t0 = Clock::now();
    for (int i = 0; i < 20000; i++) {
        auto a = Clock::now();
        bool ok = s->send(ev[0].id, 0x0027, chunk);
        double ms = std::chrono::duration<double, std::milli>(Clock::now() - a).count();
        if (ms > worstMs) worstMs = ms;
        if (!ok) {
            dropped = true;
            break;
        }
        sent++;
    }
    double total = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    std::printf("  slow client: %d sends accepted before drop, worst send() %.3f ms, total %.1f ms, queued %zu\n", sent,
                worstMs, total, s->queuedBytes(ev[0].id));
    CHECK(dropped);
    CHECK(worstMs < 50.0);  // never waited on the socket
    std::vector<Event> dis;
    CHECK(waitEvents(*s, dis, 1));
    bool sawDisc = false;
    for (auto& e : dis)
        if (e.kind == Event::Kind::Disconnected) sawDisc = true;
    CHECK(sawDisc);
    CHECK(s->stats().droppedSlow >= 1);

    // meanwhile a healthy client on the same server is unaffected
    Client d;
    CHECK(d.connect(s->port()));
    CHECK(d.login(guestLoginBlob()));
    std::vector<Event> e2;
    CHECK(waitEvents(*s, e2, 1));
    for (auto& e : e2)
        if (e.kind == Event::Kind::Connected) {
            CHECK(s->send(e.id, 0x27, Bytes{7}));
            uint16_t ty;
            Bytes pl;
            CHECK(d.recvPlain(ty, pl) && pl == Bytes{7});
        }
}

// Inbound flood: a client that sends faster than the game thread polls is paused, not buffered without bound.
void inboundBackpressure() {
    ServerConfig cfg;
    cfg.bindAddr = "127.0.0.1";
    cfg.maxPendingEvents = 64;
    std::unique_ptr<Server> s(mk(cfg));
    Client c;
    CHECK(c.connect(s->port()));
    CHECK(c.login(guestLoginBlob()));
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, 1));
    const int N = 5000;
    std::thread tx([&] {
        for (int i = 0; i < N; i++) c.sendC2S(0x0002, Bytes(200, uint8_t(i)));
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    size_t pendingAtPause;
    {
        std::vector<Event> tmp;
        s->poll(tmp);
        pendingAtPause = tmp.size();
        ev.insert(ev.end(), tmp.begin(), tmp.end());
    }
    std::printf("  inbound: %zu events buffered while the game thread slept (cap 64), pauses=%llu\n", pendingAtPause,
                (unsigned long long)s->stats().readPauses.load());
    CHECK(pendingAtPause < 64 + 400);
    size_t got = 0;
    auto end = Clock::now() + std::chrono::seconds(10);
    while (got < size_t(N) && Clock::now() < end) {
        std::vector<Event> tmp;
        s->poll(tmp);
        for (auto& e : tmp)
            if (e.kind == Event::Kind::Frame) got++;
        got += 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    for (auto& e : ev)
        if (e.kind == Event::Kind::Frame) got++;
    tx.join();
    CHECK_MSG(got == size_t(N), "got " + std::to_string(got) + " framesIn " +
                                    std::to_string(s->stats().framesIn.load()) + " bad " +
                                    std::to_string(s->stats().badChecksum.load()) + " framingErr " +
                                    std::to_string(s->stats().framingErrors.load()));
    CHECK(s->stats().readPauses >= 1);
}

// Large frames are bounded by the bytes they hold, not only by their count.
void inboundByteBackpressure() {
    ServerConfig cfg;
    cfg.bindAddr = "127.0.0.1";
    cfg.maxPendingBytes = 1u << 20;
    std::unique_ptr<Server> s(mk(cfg));
    Client c;
    CHECK(c.connect(s->port()));
    CHECK(c.login(guestLoginBlob()));
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, 1));
    const int N = 200;  // 12 MB, against 4096 frames of room
    std::thread tx([&] {
        for (int i = 0; i < N; i++) c.sendC2S(0x0002, Bytes(60000, uint8_t(i)));
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(500));
    size_t held = 0, got = 0;
    {
        std::vector<Event> tmp;
        s->poll(tmp);
        for (auto& e : tmp)
            if (e.kind == Event::Kind::Frame) held += e.body.size(), got++;
    }
    CHECK_MSG(held < (1u << 20) + 4 * 65536, "held " + std::to_string(held) + " bytes");
    auto end = Clock::now() + std::chrono::seconds(10);
    while (got < size_t(N) && Clock::now() < end) {
        std::vector<Event> tmp;
        s->poll(tmp);
        for (auto& e : tmp)
            if (e.kind == Event::Kind::Frame) got++;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    tx.join();
    CHECK(got == size_t(N));
    CHECK(s->stats().readPauses >= 1);
}

// A client that pings before the handshake and never reads the answers must not make the server hold them.
void helloFlood() {
    ServerConfig cfg;
    cfg.bindAddr = "127.0.0.1";
    cfg.handshakeTimeoutMs = 60000;  // the deadline is not what ends it
    std::unique_ptr<Server> s(mk(cfg));
    Client c;
    CHECK(c.connect(s->port()));
    int small = 4096;
    ::setsockopt(c.fd, SOL_SOCKET, SO_RCVBUF, &small, sizeof small);
    Bytes ping;
    for (int i = 0; i < 16384; i++) appendFrame(ping, 0, Bytes{});
    auto t0 = Clock::now();
    bool dropped = false;
    for (int i = 0; i < 4096 && !dropped; i++) {  // up to 256 MiB of pings
        size_t o = 0;
        while (o < ping.size()) {
            ssize_t r = ::send(c.fd, ping.data() + o, ping.size() - o, MSG_NOSIGNAL);
            if (r <= 0) {
                dropped = true;
                break;
            }
            o += size_t(r);
        }
    }
    CHECK(dropped);
    CHECK(Clock::now() - t0 < std::chrono::seconds(20));
    CHECK(s->stats().handshakeFailed >= 1);
}

void relogin() {
    ServerConfig cfg;
    cfg.bindAddr = "127.0.0.1";
    cfg.handshakeTimeoutMs = 400;
    std::unique_ptr<Server> s(mk(cfg));
    Client c;
    CHECK(c.connect(s->port()));
    CHECK(c.login(guestLoginBlob()));
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, 1));
    if (ev.empty()) return;
    const ConnId id = ev[0].id;
    const std::string who = ev[0].ckey;
    for (int round = 0; round < 3; round++) {
        CHECK(s->send(id, 0x27, {uint8_t(round)}));
        s->askRelogin(id);
        uint16_t ty;
        Bytes pl;
        CHECK(c.recvPlain(ty, pl) && ty == 0x27 && pl == Bytes{uint8_t(round)});  // what was sent before comes first
        CHECK(c.recvPlain(ty, pl) && ty == kMsgReboot && pl.empty());
        // Waiting for it to come back is not a login under way, whose deadline is short.
        if (round == 1) std::this_thread::sleep_for(std::chrono::milliseconds(700));
        c.sendC2S(0x0002, {1, 2, 3});  // for the world that is gone
        c.sendC2S(kMsgWorldLogin, guestLoginBlob());
        const uint32_t old = c.key;
        CHECK(c.loginAgain(guestLoginBlob()));
        CHECK(c.key != old);
        ev.clear();
        CHECK(waitEvents(*s, ev, 1));
        CHECK(ev.size() == 1 && ev[0].kind == Event::Kind::Connected && ev[0].id == id && ev[0].key == c.key);
        CHECK(ev.size() == 1 && ev[0].ckey == who);
        c.sendC2S(0x00b7, {uint8_t(round)});
        ev.clear();
        CHECK(waitEvents(*s, ev, 1));
        CHECK(ev.size() == 1 && ev[0].type == 0xb7 && ev[0].body == Bytes{uint8_t(round)});
    }
    CHECK(s->stats().accepted == 1);
    // One that sends no handshake to answer is dropped, and one that leaves meanwhile is reported.
    s->askRelogin(id);
    Client d;
    CHECK(d.connect(s->port()));
    CHECK(d.login(guestLoginBlob()));
    ev.clear();
    CHECK(waitEvents(*s, ev, 1));
    if (ev.empty()) return;
    s->askRelogin(ev[0].id);
    uint16_t ty;
    Bytes pl;
    CHECK(c.recvPlain(ty, pl) && ty == kMsgReboot);
    c.sendC2S(kMsgHandshake, {1, 2, 3});
    CHECK(!c.recvPlain(ty, pl));
    ::close(d.fd);
    d.fd = -1;
    ev.clear();
    CHECK(waitEvents(*s, ev, 2));
    CHECK(ev.size() == 2 && ev[0].kind == Event::Kind::Disconnected && ev[1].kind == Event::Kind::Disconnected);
}

// The word that the world reboots can leave while the network thread is busy with what was sent before it: the answer is
// still taken for one.
void reloginAtOnce() {
    ServerConfig cfg;
    cfg.bindAddr = "127.0.0.1";
    std::unique_ptr<Server> s(mk(cfg));
    Client c;
    CHECK(c.connect(s->port()));
    CHECK(c.login(guestLoginBlob()));
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, 1));
    if (ev.empty()) return;
    const ConnId id = ev[0].id;
    for (int round = 0; round < 400; round++) {
        const int before = round % 40;
        for (int i = 0; i < before; i++) s->send(id, 0x27, {uint8_t(i)});
        s->askRelogin(id);
        uint16_t ty = 0;
        Bytes pl;
        for (int i = 0; i <= before; i++) CHECK(c.recvPlain(ty, pl));
        if (ty != kMsgReboot || !c.loginAgain(guestLoginBlob())) {
            std::printf("round %d: no answer\n", round);
            CHECK(false);
            return;
        }
        ev.clear();
        CHECK(waitEvents(*s, ev, 1));
    }
}

void reloginTimeout() {
    ServerConfig cfg;
    cfg.bindAddr = "127.0.0.1";
    cfg.reloginTimeoutMs = 200;
    std::unique_ptr<Server> s(mk(cfg));
    Client c;
    CHECK(c.connect(s->port()));
    CHECK(c.login(guestLoginBlob()));
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, 1));
    if (ev.empty()) return;
    s->askRelogin(ev[0].id);
    ev.clear();
    CHECK(waitEvents(*s, ev, 1));
    CHECK(ev.size() == 1 && ev[0].kind == Event::Kind::Disconnected);
}

}  // namespace

struct FakeHub {
    int listener = -1;
    uint16_t port = 0;
    std::thread th;
    std::atomic<bool> stop{false};
    std::atomic<int> verifies{0};
    int delayMs = 0;             // before each verdict
    std::atomic<int> silent{0};  // this many queries get the connection closed instead of a verdict
    std::vector<std::thread> peers;
    int8_t code = 1;
    std::string certStr = "030123456789abcdef01234567";
    uint32_t nonce = 0x11223344;
    std::mutex qmu;
    Bytes lastQuery;

    void start() {
        listener = ::socket(AF_INET, SOCK_STREAM, 0);
        int one = 1;
        ::setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        ::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        ::bind(listener, reinterpret_cast<sockaddr*>(&a), sizeof a);
        ::listen(listener, 256);
        socklen_t sl = sizeof a;
        ::getsockname(listener, reinterpret_cast<sockaddr*>(&a), &sl);
        port = ntohs(a.sin_port);
        th = std::thread([this] { loop(); });
    }
    ~FakeHub() {
        stop = true;
        if (listener >= 0) {
            ::shutdown(listener, SHUT_RDWR);
            ::close(listener);
        }
        if (th.joinable()) th.join();
        for (auto& t : peers) t.join();
    }
    void loop() {
        while (!stop) {
            pollfd p{listener, POLLIN, 0};
            if (::poll(&p, 1, 100) <= 0) continue;
            int fd = ::accept(listener, nullptr, nullptr);
            if (fd < 0) continue;
            peers.emplace_back([this, fd] {
                serve(fd);
                ::close(fd);
            });
        }
    }
    static void sendFrame(int fd, uint16_t type, const Bytes& payload) {
        Bytes w;
        put16be(w, type);
        put16be(w, uint16_t(payload.size()));
        w.insert(w.end(), payload.begin(), payload.end());
        ::send(fd, w.data(), w.size(), MSG_NOSIGNAL);
    }
    static bool readFrame(int fd, uint16_t& type, Bytes& payload, Bytes& buf) {
        for (;;) {
            if (buf.size() >= 4) {
                uint16_t t = uint16_t(buf[0] << 8 | buf[1]);
                uint16_t len = uint16_t(buf[2] << 8 | buf[3]);
                if (buf.size() >= size_t(4) + len) {
                    type = t;
                    payload.assign(buf.begin() + 4, buf.begin() + 4 + len);
                    buf.erase(buf.begin(), buf.begin() + 4 + len);
                    return true;
                }
            }
            uint8_t b[4096];
            ssize_t n = ::recv(fd, b, sizeof b, 0);
            if (n <= 0) return false;
            buf.insert(buf.end(), b, b + n);
        }
    }
    void serve(int fd) {
        Bytes p42(29, 0);
        put32le_at(p42, 12, nonce);
        sendFrame(fd, 0x0042, p42);
        Bytes buf, payload;
        uint16_t type = 0;
        for (int i = 0; i < 16; i++) {
            if (!readFrame(fd, type, payload, buf)) return;
            if (type == 0x0048) break;
        }
        if (type != 0x0048) return;
        Bytes plain;
        bool ok = false;
        if (decryptBody(payload, nonce, plain, ok) && ok) {
            std::lock_guard<std::mutex> g(qmu);
            lastQuery = plain;
        }
        verifies++;
        if (silent > 0) {
            silent--;
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(delayMs));
        Bytes rp;
        rp.push_back(uint8_t(code));
        rp.insert(rp.end(), certStr.begin(), certStr.end());
        sendFrame(fd, 0x0043, encryptBody(rp, nonce));
    }
    static void put32le_at(Bytes& b, size_t o, uint32_t v) {
        b[o] = uint8_t(v);
        b[o + 1] = uint8_t(v >> 8);
        b[o + 2] = uint8_t(v >> 16);
        b[o + 3] = uint8_t(v >> 24);
    }
    // The query body is [u32 cauthKey][u32 token][cstr ckey][cstr ip][cstr machine][cstr hub][cstr pw][cstr bans].
    uint32_t token() {
        std::lock_guard<std::mutex> g(qmu);
        return lastQuery.size() >= 8 ? get32le(lastQuery.data() + 4) : 0;
    }
    std::string field(int idx) {
        std::lock_guard<std::mutex> g(qmu);
        std::string cur;
        int n = 0;
        for (size_t i = 8; i < lastQuery.size(); i++) {
            if (lastQuery[i] == 0) {
                if (n == idx) return cur;
                cur.clear();
                n++;
            } else {
                cur.push_back(char(lastQuery[i]));
            }
        }
        return "";
    }
};

// A real account-shaped 0x1a body: name "Withintestacct", its cauthKey, a 16-byte machine
// digest, and the 0x16 trailer marker, built with the obfuscating cipher the loader reverses.
const Bytes& acctCred() {
    static const Bytes b = {0x00, 0x00, 0x12, 0x58, 0xd6, 0xb6, 0x02, 0xb9, 0x02, 0xf8, 0x1d, 0x0c, 0x6e,
                            0x43, 0xa2, 0x5e, 0xad, 0x9d, 0x36, 0x8a, 0x5f, 0xa8, 0x40, 0x00, 0xef, 0xbe,
                            0xad, 0xde, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
                            0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x16, 0x00, 0x00, 0x00, 0x00, 0x00};
    return b;
}

// The same record under another key, which the record ends with a NUL. No day of issue or expiry.
Bytes acctCredFor(const std::string& key) {
    static const uint8_t pad[8] = {0x3c, 0x7c, 0x33, 0x5e, 0x0a, 0x71, 0x0d, 0x5b};
    Bytes p{uint8_t(key.size() + 1)};
    p.insert(p.end(), key.begin(), key.end());
    p.insert(p.end(), 5, 0);
    uint8_t x = 0, sum = 0, run = 0;
    for (uint8_t b : p) x ^= b;
    p.push_back(x);
    for (uint8_t b : p) sum += b;
    p.push_back(sum);
    for (size_t i = p.size(), j = 0; i-- > 0; j = (j + 1) & 7) {
        const uint8_t b = p[i];
        p[i] = uint8_t(b + run + pad[j]);
        run += b;
    }
    Bytes out{0, 0};
    out.insert(out.end(), p.begin(), p.end());
    out.insert(out.end(), acctCred().end() - 28, acctCred().end());
    return out;
}

// Answers the challenge that has to come next, and returns the type of what the server says to that.
int answerChallenge(Client& c, Bytes& pl, uint32_t token = 7) {
    uint16_t t = 0;
    if (!c.recvPlain(t, pl) || t != 0x001c) return -1;
    Bytes ans{0};
    put32le(ans, token);
    c.sendC2S(0x0036, ans);
    return c.recvPlain(t, pl) ? t : -1;
}

// The whole remote-account path against a local fake hub: a non-loopback client is challenged (0x001c),
// answers with its token (0x0036), the server relays it, and the verdict decides between admission and refusal.
void hubCertify() {
    const std::string kCert = "030123456789abcdef01234567";

    {  // certified: empty 0x0036 ack, non-guest admit under the account name, keys re-keyed on both sides
        FakeHub hub;
        hub.start();
        ServerConfig cfg;
        cfg.hubHost = "127.0.0.1";
        cfg.hubPort = hub.port;
        std::unique_ptr<Server> s(mk(std::move(cfg)));
        Client c;
        CHECK(c.connectFrom(s->port(), "127.0.0.2"));
        CHECK(c.login(acctCred(), false));
        uint16_t t = 0;
        Bytes pl;
        CHECK(c.recvPlain(t, pl));
        CHECK(t == 0x001c && pl.size() == 1 && pl[0] == 0);
        const uint32_t token = 0xA1B2C3D4;
        Bytes ans{0};
        put32le(ans, token);
        c.sendC2S(0x0036, ans);
        CHECK(c.recvPlain(t, pl));  // empty ack under the old key
        CHECK(t == 0x0036 && pl.empty());
        c.key = rekeyedLoginKey(kCert, c.key);  // the client re-keys to match the server
        std::vector<Event> ev;
        CHECK(waitEvents(*s, ev, 1));
        if (ev.empty()) return;
        CHECK(ev[0].kind == Event::Kind::Connected && !ev[0].guest && ev[0].ckey == "Withintestacct");
        CHECK(ev[0].key == c.key);
        CHECK(hub.verifies.load() == 1 && hub.token() == token && hub.field(0) == "withintestacct");
        CHECK(hub.field(4) == "d41d8cd98f00b204e9800998ecf8427e");  // md5(""), an anonymous server's hub password
        CHECK(s->send(ev[0].id, 0x0042, Bytes{1, 2, 3}));
        CHECK(c.recvPlain(t, pl) && t == 0x0042 && pl == Bytes({1, 2, 3}));  // decrypts under the new key
    }

    {  // refused: the hub denies it, so the server sends disconnect reason 9 and admits no one
        FakeHub hub;
        hub.code = 0;
        hub.certStr = "No such certificate.";
        hub.start();
        ServerConfig cfg;
        cfg.hubHost = "127.0.0.1";
        cfg.hubPort = hub.port;
        std::unique_ptr<Server> s(mk(std::move(cfg)));
        Client c;
        CHECK(c.connectFrom(s->port(), "127.0.0.2"));
        CHECK(c.login(acctCred(), false));
        uint16_t t = 0;
        Bytes pl;
        CHECK(c.recvPlain(t, pl) && t == 0x001c);
        Bytes ans{0};
        put32le(ans, uint32_t(1));
        c.sendC2S(0x0036, ans);
        CHECK(c.recvPlain(t, pl));
        CHECK(t == kMsgConnect && pl == Bytes({9, 0}));
        std::vector<Event> ev;
        waitEvents(*s, ev, 1, 500);
        for (const auto& e : ev) CHECK(e.kind != Event::Kind::Connected);
    }

    {  // the client never answers the challenge: it is refused, no guest, and the hub is never asked
        FakeHub hub;
        hub.start();
        ServerConfig cfg;
        cfg.hubHost = "127.0.0.1";
        cfg.hubPort = hub.port;
        cfg.certTimeoutMs = 400;
        std::unique_ptr<Server> s(mk(std::move(cfg)));
        Client c;
        CHECK(c.connectFrom(s->port(), "127.0.0.2"));
        CHECK(c.login(acctCred(), false));
        uint16_t t = 0;
        Bytes pl;
        CHECK(c.recvPlain(t, pl) && t == 0x001c);
        CHECK(c.recvPlain(t, pl) && t == kMsgConnect && pl == Bytes({9, 0}));
        std::vector<Event> ev;
        CHECK(!waitEvents(*s, ev, 1, 100));
        CHECK(hub.verifies.load() == 0);
    }

    {  // a loopback account login is trusted directly, and the hub is never asked
        FakeHub hub;
        hub.start();
        ServerConfig cfg;
        cfg.hubHost = "127.0.0.1";
        cfg.hubPort = hub.port;
        std::unique_ptr<Server> s(mk(std::move(cfg)));
        Client c;
        CHECK(c.connect(s->port()));  // 127.0.0.1
        CHECK(c.login(acctCred(), false));
        std::vector<Event> ev;
        CHECK(waitEvents(*s, ev, 1));
        CHECK(!ev.empty() && ev[0].kind == Event::Kind::Connected && !ev[0].guest && ev[0].ckey == "Withintestacct");
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
        CHECK(hub.verifies.load() == 0);
    }
}

// One exchange that fails costs that player their login and nobody else theirs.
void hubDropsOne() {
    FakeHub hub;
    hub.silent = 1;
    hub.start();
    ServerConfig cfg;
    cfg.hubHost = "127.0.0.1";
    cfg.hubPort = hub.port;
    std::unique_ptr<Server> s(mk(std::move(cfg)));
    Bytes pl;
    Client a, b;
    CHECK(a.connectFrom(s->port(), "127.0.0.2") && a.login(acctCredFor("First"), false));
    CHECK(answerChallenge(a, pl) == kMsgConnect && pl == Bytes({9, 0}));
    CHECK(b.connectFrom(s->port(), "127.0.0.2") && b.login(acctCredFor("Second"), false));
    CHECK(answerChallenge(b, pl) == 0x0036);
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, 1));
    CHECK(ev.size() == 1 && ev[0].kind == Event::Kind::Connected && !ev[0].guest && ev[0].ckey == "Second");
}

// One address may have so many questions before the hub at a time; the next is refused, another address is not.
void hubPerAddress() {
    for (const char* a : {"2001:db8:1:2::5", "2001:db8:1:2:9:9:9:9", "2001:db8:1:2::"})
        CHECK(addressGroup(a) == "2001:db8:1:2");
    CHECK(addressGroup("::1") == "0:0:0:0" && addressGroup("fe80::1") == "fe80:0:0:0");
    CHECK(addressGroup("192.0.2.1") == "192.0.2.1");
    FakeHub hub;
    hub.delayMs = 600;
    hub.start();
    ServerConfig cfg;
    cfg.hubHost = "127.0.0.1";
    cfg.hubPort = hub.port;
    cfg.certsPerAddress = 2;
    std::unique_ptr<Server> s(mk(std::move(cfg)));
    Client c[5];
    const char* from[5] = {"127.0.0.2", "127.0.0.2", "127.0.0.2", "127.0.0.3", "127.0.0.2"};
    uint16_t t = 0;
    Bytes pl, ans{0};
    put32le(ans, 7);
    auto ask = [&](int i) {
        CHECK(c[i].connectFrom(s->port(), from[i]) && c[i].login(acctCredFor("Asker" + std::to_string(i)), false));
        CHECK(c[i].recvPlain(t, pl) && t == 0x001c);
        c[i].sendC2S(0x0036, ans);
    };
    for (int i = 0; i < 4; i++) ask(i);
    CHECK(c[2].recvPlain(t, pl) && t == kMsgConnect && pl == Bytes({9, 0}));
    for (int i : {0, 1, 3}) CHECK(c[i].recvPlain(t, pl) && t == 0x0036);
    ask(4);  // the first two are settled
    CHECK(c[4].recvPlain(t, pl) && t == 0x0036);
}

// A full server certifies everyone, and after a restart lets them in again without asking the hub, unless one comes
// back as somebody else.
void hubRestart() {
    constexpr int kPlayers = 80;
    FakeHub hub;
    hub.delayMs = 50;
    hub.start();
    ServerConfig cfg;
    cfg.hubHost = "127.0.0.1";
    cfg.hubPort = hub.port;
    cfg.certsPerAddress = kPlayers;
    std::unique_ptr<Server> s(mk(std::move(cfg)));
    std::vector<std::unique_ptr<Client>> cs;
    std::vector<int> said(kPlayers);
    std::vector<std::thread> ts;
    for (int i = 0; i < kPlayers; i++) cs.push_back(std::make_unique<Client>());
    for (int i = 0; i < kPlayers; i++)
        ts.emplace_back([&, i] {
            Client& c = *cs[i];
            Bytes pl;
            if (!c.connectFrom(s->port(), "127.0.0.2") || !c.login(acctCredFor("Player" + std::to_string(i)), false))
                return;
            said[i] = answerChallenge(c, pl);
            c.key = rekeyedLoginKey(hub.certStr, c.key);
        });
    for (auto& t : ts) t.join();
    CHECK(std::count(said.begin(), said.end(), 0x0036) == kPlayers);
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, kPlayers));
    CHECK(hub.verifies.load() == kPlayers);
    for (const auto& e : ev) s->askRelogin(e.id);
    ev.clear();
    uint16_t t = 0;
    Bytes pl;
    for (int i = 0; i < kPlayers; i++) {
        CHECK(cs[i]->recvPlain(t, pl) && t == kMsgReboot);
        CHECK(cs[i]->loginAgain(acctCredFor(i ? "Player" + std::to_string(i) : "Somebodyelse")));
    }
    CHECK(waitEvents(*s, ev, kPlayers - 1));
    CHECK(ev.size() == kPlayers - 1 && hub.verifies.load() == kPlayers);
    for (const auto& e : ev)
        CHECK(e.kind == Event::Kind::Connected && !e.guest && e.ckey.starts_with("Player") && e.ckey != "Player0");
    CHECK(answerChallenge(*cs[0], pl) == 0x0036 && hub.verifies.load() == kPlayers + 1);
}

void accountKeys() {
    FakeHub hub;
    hub.start();
    ServerConfig cfg;
    cfg.hubHost = "127.0.0.1";
    cfg.hubPort = hub.port;
    std::unique_ptr<Server> s(mk(std::move(cfg)));
    for (const char* from : {"127.0.0.1", "127.0.0.2"})
        for (const std::string& key :
             {std::string("<b>x</b>"), std::string("a\"b"), std::string("a\\b"), std::string("a\xff"),
              std::string("-- --"), std::string(), std::string("|male"), std::string("guest"), std::string("Guest-5"),
              std::string("Guest-5|male"), std::string(31, 'z')}) {
            Client c;
            uint16_t t = 0;
            Bytes pl;
            CHECK(c.connectFrom(s->port(), from) && c.login(acctCredFor(key), false));
            CHECK(c.recvPlain(t, pl) && t == kMsgConnect && pl == Bytes({6, 0}));
        }
    Client longest, record;
    CHECK(longest.connect(s->port()) && longest.login(acctCredFor(std::string(30, 'z') + "|male"), false));
    std::vector<Event> ev;
    CHECK(waitEvents(*s, ev, 1));
    CHECK(ev.size() == 1 && ev[0].ckey == std::string(30, 'z'));
    // With the hub to ask, a remote record that names nobody is refused as well.
    Bytes broken = acctCred(), pl;
    broken[5] ^= 0x20;
    uint16_t t = 0;
    CHECK(record.connectFrom(s->port(), "127.0.0.2") && record.login(broken, false));
    CHECK(record.recvPlain(t, pl) && t == kMsgConnect && pl == Bytes({9, 0}));
    CHECK(hub.verifies.load() == 0);
}

int main() {
    happyPath();
    handshakeErrors();
    hubCertify();
    hubDropsOne();
    hubPerAddress();
    hubRestart();
    accountKeys();
    slowClient();
    inboundBackpressure();
    inboundByteBackpressure();
    helloFlood();
    relogin();
    reloginAtOnce();
    reloginTimeout();
    return tu::finish("server_test");
}
