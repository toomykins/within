// A small blocking client for the loopback tests: handshake, login and both directions of framing.
#pragma once
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#include <functional>
#include "../cipher.h"
#include "../frame.h"
#include "../login.h"
#include "../resid.h"

namespace tu {
using namespace within::net;

// The login credential of a client without an account: the fixed first 16 bytes, a number the client keeps per
// server, the 16-byte digest that stands for the machine, and the computer id that follows from the digest, masked.
// A server creates no client when the last two do not agree.
inline Bytes guestCredential(uint32_t clientKey, const uint8_t (&machine)[16]) {
    Bytes b(kGuestScaffold, kGuestScaffold + 16);
    put32le(b, clientKey);
    b.push_back(0x7f);
    b.insert(b.end(), machine, machine + 16);
    const std::string hex = toHex(machine, 16);
    put32le(b, resId(reinterpret_cast<const uint8_t*>(hex.data()), hex.size()) ^ 0x3c201960u);
    b.push_back(0x1a);
    b.resize(47);
    return b;
}

// The tests' own guest, with a made-up machine.
inline const Bytes& guestLoginBlob() {
    static const uint8_t machine[16] = {'w', 'i', 't', 'h', 'i', 'n', ' ', 't', 'e', 's', 't', ' ', 'u', 's', 'e', 'r'};
    static const Bytes b = guestCredential(0x01020304, machine);
    return b;
}

// A real account-shaped 0x1a body: name "Withintestacct", its cauthKey, a 16-byte machine
// digest, and the 0x16 trailer marker, built with the obfuscating cipher the loader reverses.
inline const Bytes& acctCred() {
    static const Bytes b = {0x00, 0x00, 0x12, 0x58, 0xd6, 0xb6, 0x02, 0xb9, 0x02, 0xf8, 0x1d, 0x0c, 0x6e,
                            0x43, 0xa2, 0x5e, 0xad, 0x9d, 0x36, 0x8a, 0x5f, 0xa8, 0x40, 0x00, 0xef, 0xbe,
                            0xad, 0xde, 0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
                            0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x16, 0x00, 0x00, 0x00, 0x00, 0x00};
    return b;
}

struct Client {
    int fd = -1;
    uint32_t base = 0, key = 0;
    FrameParser parser{FrameParser::Mode::Plain};
    uint16_t seq = 0;

    bool connect(uint16_t port) {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        ::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        timeval tv{5, 0};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        return ::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
    }
    // Connects with a chosen loopback source address, so the server sees a non-127.0.0.1 peer.
    bool connectFrom(uint16_t port, const char* srcIp) {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in src{};
        src.sin_family = AF_INET;
        ::inet_pton(AF_INET, srcIp, &src.sin_addr);
        if (::bind(fd, reinterpret_cast<sockaddr*>(&src), sizeof src) != 0) return false;
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(port);
        ::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
        timeval tv{5, 0};
        ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        return ::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
    }
    ~Client() {
        if (fd >= 0) ::close(fd);
    }
    void sendRaw(const Bytes& b) {
        size_t o = 0;
        while (o < b.size()) {
            ssize_t r = ::send(fd, b.data() + o, b.size() - o, MSG_NOSIGNAL);
            if (r <= 0) break;
            o += size_t(r);
        }
    }
    bool readFrame(Frame& f) {
        for (;;) {
            auto st = parser.next(f);
            if (st == FrameParser::Status::Ok) return true;
            if (st == FrameParser::Status::Error) return false;
            uint8_t buf[65536];
            ssize_t n = ::recv(fd, buf, sizeof buf, 0);
            if (n <= 0) return false;
            parser.feed(buf, size_t(n));
        }
    }
    // The c2s layout: [seq][type][len][body], body enciphered under K_login with a checksum.
    void sendC2S(uint16_t type, const Bytes& plain, bool corrupt = false) {
        Bytes enc = encryptBody(plain, key);
        if (corrupt) enc.back() ^= 0x55;
        Bytes w;
        put16be(w, seq++);
        appendFrame(w, type, enc);
        sendRaw(w);
    }
    using Credential = std::function<Bytes(const Bytes& nonce)>;
    bool login(const Bytes& cred, bool sendPing = true) {
        return login([&](const Bytes&) { return cred; }, sendPing);
    }
    bool login(const Credential& cred, bool sendPing = true) {
        if (sendPing) {
            Bytes ping;
            appendFrame(ping, 0, Bytes{});
            sendRaw(ping);
            Frame f;
            if (!readFrame(f) || f.type != 0 || f.payload != Bytes({0, 0})) return false;
        }
        FieldWriter w;
        w.putInt32(516);
        w.putInt32(276);
        w.putInt32(0x65eee632);
        w.putInt32(0x06940000);
        w.putInt32(0);
        w.putInt16(0);
        Bytes hs;
        appendFrame(hs, kMsgHandshake, w.bytes());
        sendRaw(hs);
        ClientHandshake ch;
        parseClientHandshake(w.bytes(), ch);
        base = ch.baseKey();
        Frame f;
        if (!readFrame(f) || f.type != kMsgHandshake) return false;
        Bytes plain;
        bool ok;
        if (!decryptBody(f.payload, base, plain, ok) || !ok || plain.size() < 11) return false;
        key = loginKey(base, plain.data() + 11, plain.size() - 11);
        parser.setMode(FrameParser::Mode::Plain, kMaxExtPayload);
        Bytes lg;
        put16be(lg, seq++);
        appendFrame(lg, kMsgWorldLogin, encryptBody(cred(Bytes(plain.begin() + 11, plain.end())), key));
        sendRaw(lg);
        return true;
    }
    // The login after the server said it reboots, on the same connection and with the frame sequence going on.
    bool loginAgain(const Bytes& cred) {
        return loginAgain([&](const Bytes&) { return cred; });
    }
    bool loginAgain(const Credential& cred) {
        FieldWriter w;
        w.putInt32(516);
        w.putInt32(276);
        w.putInt32(0x11223344);
        w.putInt16(0x0694);
        w.putInt32(0);
        w.putInt16(0);
        sendC2S(kMsgHandshake, w.bytes());
        base = 0x11223344u + (276u << 16) + 516u;
        Frame f;
        if (!readFrame(f) || f.type != kMsgHandshake) return false;
        Bytes plain;
        bool ok;
        if (!decryptBody(f.payload, base, plain, ok) || !ok || plain.size() < 11) return false;
        key = loginKey(base, plain.data() + 11, plain.size() - 11);
        sendC2S(kMsgWorldLogin, cred(Bytes(plain.begin() + 11, plain.end())));
        return true;
    }
    bool recvPlain(uint16_t& type, Bytes& plain) {
        Frame f;
        if (!readFrame(f)) return false;
        bool ok;
        type = f.type;
        return decryptBody(f.payload, key, plain, ok) && ok;
    }
};

}  // namespace tu
