// Framing properties, nonce rules and a few known answers of the wire primitives.
#include "../cipher.h"
#include "../frame.h"
#include "../hublink.h"
#include "../link.h"
#include "../login.h"
#include "../resid.h"
#include "testutil.h"

using namespace within::net;

// Any chunking of a byte stream must yield the same frames.
static void chunkingProperty() {
    uint64_t s = 0x9E3779B97F4A7C15ull;
    auto rnd = [&] {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    };
    std::vector<Frame> want;
    Bytes wire;
    for (int i = 0; i < 300; i++) {
        size_t n = (rnd() % 40 == 0) ? 65536 + rnd() % 5000 : rnd() % 400;
        Frame f;
        f.type = uint16_t(rnd() % 0x3ff);
        f.payload.resize(n);
        for (auto& c : f.payload) c = uint8_t(rnd());
        if (f.type == kExtHeaderType) f.type = 1;
        appendFrame(wire, f.type, f.payload);
        want.push_back(std::move(f));
    }
    for (int trial = 0; trial < 20; trial++) {
        FrameParser p;
        size_t pos = 0, got = 0;
        while (pos < wire.size()) {
            size_t n = 1 + rnd() % (trial == 0 ? 1 : 3000);
            if (pos + n > wire.size()) n = wire.size() - pos;
            p.feed(wire.data() + pos, n);
            pos += n;
            Frame f;
            while (p.next(f) == FrameParser::Status::Ok) {
                CHECK(got < want.size() && f.type == want[got].type && f.payload == want[got].payload);
                got++;
            }
        }
        CHECK(got == want.size() && p.buffered() == 0);
    }
    // client layout: [seq][type][len]
    Bytes c2s = {0x12, 0x34, 0x00, 0x2a, 0x00, 0x02, 0xaa, 0xbb, 0x00, 0x01};
    FrameParser cp(FrameParser::Mode::ClientSeq);
    cp.feed(c2s.data(), c2s.size());
    Frame f;
    uint16_t seq = 0;
    CHECK(cp.next(f, &seq) == FrameParser::Status::Ok && seq == 0x1234 && f.type == 0x2a &&
          f.payload == Bytes({0xaa, 0xbb}));
    CHECK(cp.next(f, &seq) == FrameParser::Status::NeedMore && cp.buffered() == 2);
    // a payload limit refuses an over-large claim without buffering it
    FrameParser lim(FrameParser::Mode::Plain, 100);
    Bytes claim = {0x00, 0x09, 0x01, 0x00};
    lim.feed(claim.data(), claim.size());
    CHECK(lim.next(f) == FrameParser::Status::Error);
}

// 65535 bytes still fit the short header; one more needs the extended one, whose length has a bound of its own.
static void extendedHeader() {
    Bytes a, b;
    appendFrame(a, 0x9f, Bytes(65535, 1));
    appendFrame(b, 0x9f, Bytes(65536, 1));
    CHECK(a.size() == 4 + 65535 && a[0] == 0x00 && a[1] == 0x9f);
    CHECK(b.size() == 10 + 65536 && b[0] == 0x00 && b[1] == 0xa0);
    Bytes big = {0x00, 0xa0, 0x00, 0x06, 0x00, 0x9f, 0x01, 0x00, 0x00, 0x00};
    FrameParser q;
    q.feed(big.data(), big.size());
    Frame f;
    CHECK(q.next(f) == FrameParser::Status::Error);
}

static void nonces() {
    for (int i = 0; i < 2000; i++) {
        Bytes n = newNonce();
        CHECK(n.size() == 20 && nonceOk(n.data(), n.size()));
    }
    Bytes zeros(20, 0);
    CHECK(!nonceOk(zeros.data(), zeros.size()));
}

static Bytes text(const std::string& s) { return Bytes(s.begin(), s.end()); }
static std::string hex(const Bytes& b) { return toHex(b.data(), b.size()); }

// The examples of FIPS 180-4 and RFC 4231, and lengths around the block.
static void proofs() {
    CHECK(hex(sha256({})) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(hex(sha256(text("abc"))) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(hex(sha256(text("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"))) ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    CHECK(hex(sha256(Bytes(1000000, 'a'))) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    CHECK(hex(sha256(Bytes(55, 'a'))) == "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
    CHECK(hex(sha256(Bytes(64, 'a'))) == "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
    CHECK(hex(hmacSha256("Jefe", text("what do ya want for nothing?"))) ==
          "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
    CHECK(hex(hmacSha256(std::string(131, '\xaa'), text("Test Using Larger Than Block-Size Key - Hash Key First"))) ==
          "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54");
}

// The asserted account key is read out of an account credential. These bodies were produced by the
// reference minter's inner-blob cipher for synthetic keys, so decoding them exercises the real key
// and layout, not just a round-trip of the code under test.
static void accountKeyParse() {
    const Bytes withintestplayer{0x00, 0x00, 0x0d, 0x61, 0xa3, 0x8e, 0xef, 0xd0, 0x27, 0xd8, 0x16,
                                 0x15, 0x3b, 0x1b, 0x80, 0x5d, 0xbc, 0x62, 0xaf, 0xa1, 0x3a, 0x8e,
                                 0x63, 0xac, 0x3c, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    LoginBlob a = loginBlob(withintestplayer);
    CHECK(a.accountShaped && !a.guestShaped && a.accountKey == "Withintestplayer");

    // A "|gender" suffix is dropped: client.key is the part before the first '|'.
    const Bytes zoe{0x00, 0x00, 0xb8, 0xcd, 0x25, 0x1a, 0x4e, 0x26, 0x95, 0x79, 0xcc, 0x8a, 0xd0,
                    0xcf, 0x68, 0xbc, 0x91, 0xda, 0x7a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    CHECK(loginBlob(zoe).accountKey == "Zoe");

    // A corrupted length byte (L + 7 no longer equals the blob length) yields no key.
    Bytes bad = withintestplayer;
    bad[2] ^= 0x20;
    CHECK(loginBlob(bad).accountKey.empty());
    // So does a body too short to hold a blob and its trailer.
    CHECK(loginBlob(Bytes{0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}).accountKey.empty());

    // ckey() lower-cases and keeps only alphanumerics (the '|' and '@' are dropped like any punctuation).
    CHECK(ckey("Zoe|Female") == "zoefemale" && ckey("Foo@bar") == "foobar");
}

// The hub login-certificate re-key, the nonce-keyed frame cipher the hub link reuses, and the two account fields the
// server relays to the hub.
static void hubCert() {
    const std::string cs = "030123456789abcdef01234567";
    CHECK(rekeyedLoginKey(cs, 0x00000000) == 0x72eba290);  // zero clamp
    CHECK(rekeyedLoginKey(cs, 0x00000001) == 0x00000001);
    CHECK(rekeyedLoginKey(cs, 0xcafebabe) == 0xdd061bbf);
    CHECK(rekeyedLoginKey(cs, 0x12345678) == 0x1368bf13);
    CHECK(rekeyedLoginKey(cs, 0xffffffff) == 0x17777776);
    CHECK(rekeyedLoginKey(cs, 0x6668379b) == 0x7001fd59);
    // An unusable certStr leaves the key doubled (rekey returns the seed), and <= 2 chars is a no-op.
    CHECK(rekeyedLoginKey("zz", 0x11111111) == 0x22222222);
    CHECK(rekey("03", 0x12345678) == 0x12345678);

    // The hub link's :20002 frames are scrambled with the plain body cipher keyed by the 0x0042 nonce.
    const Bytes p1{0x84, 0xeb, 0x9a, 0x13, 0x00, 0x00, 0x00, 0x00};
    Bytes w1 = encryptBody(p1.data(), p1.size(), 0xa4a0ae77);
    CHECK(hex(w1) == "fb564a73262626261c");
    const Bytes p2{0xf0, 0x30, 0x6a, 0x36, 0x00, 0x00, 0x00, 0x00};
    CHECK(hex(encryptBody(p2.data(), p2.size(), 0x57b56945)) == "35d5cf1a05050505c0");
    Bytes back;
    bool ok = false;
    CHECK(decryptBody(w1, 0xa4a0ae77, back, ok) && ok && back == p1);

    // cauthKey and the 32-hex machine digest come out of an account record (0x16 marker at size-6),
    // length-independently. Build a 59-byte record with known values at the fixed-from-end offsets.
    Bytes rec(59, 0x00);
    rec[53] = 0x16;                                                  // size-6: the trailer marker
    rec[32] = 0xef, rec[33] = 0xbe, rec[34] = 0xad, rec[35] = 0xde;  // size-27: cauthKey LE
    for (int i = 0; i < 16; i++) rec[37 + i] = uint8_t(i);           // size-22..size-6: the digest
    LoginBlob lb = loginBlob(rec);
    CHECK(lb.accountShaped && lb.cauthKey == 0xdeadbeef && lb.machine == "000102030405060708090a0b0c0d0e0f");

    CertQuery q;
    q.cauthKey = 0xdeadbeef;
    q.token = 0x11223344;
    q.ckey = "examplekey";
    q.address = "192.0.2.1";
    q.machine = "0123456789abcdef0123456789abcdef";
    Bytes plain48;
    ok = false;
    CHECK(decryptBody(encodeCertQuery(q, 0xabcdef01), 0xabcdef01, plain48, ok) && ok);
    CHECK(get32le(plain48.data()) == 0xdeadbeef && get32le(plain48.data() + 4) == 0x11223344);
    size_t o = 8;
    auto rd = [&] {
        std::string s;
        while (o < plain48.size() && plain48[o]) s.push_back(char(plain48[o++]));
        o++;
        return s;
    };
    CHECK(rd() == "examplekey" && rd() == "192.0.2.1" && rd() == "0123456789abcdef0123456789abcdef");
    CHECK(rd().empty() && rd() == "d41d8cd98f00b204e9800998ecf8427e" && rd().empty());

    // 0x0043 reply: decode under the nonce, and reject a tampered sum.
    const std::string certText = "03" + std::string(24, 'a');
    Bytes rp;
    rp.push_back(1);
    rp.insert(rp.end(), certText.begin(), certText.end());
    Bytes wire43 = encryptBody(rp.data(), rp.size(), 0x1234);
    uint8_t code = 0;
    std::string text;
    CHECK(decodeHubReply(wire43, 0x1234, code, text) && code == 1 && text == certText);
    Bytes bad43 = wire43;
    bad43.back() ^= 0x01;
    CHECK(!decodeHubReply(bad43, 0x1234, code, text));

    // /HubPorts: the second port, plain and chunked.
    uint16_t sp = 0;
    CHECK(parseHubPorts("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n\r\n6001\r\n20002\r\n", sp) && sp == 20002);
    sp = 0;
    CHECK(parseHubPorts("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nc\r\n6001\r\n20002\r\n0\r\n\r\n", sp) &&
          sp == 20002);
    CHECK(!parseHubPorts("HTTP/1.1 200 OK\r\n\r\n", sp));
}

int main() {
    proofs();
    CHECK(resId(Bytes{}) == 0xFFFFFFFFu);
    chunkingProperty();
    extendedHeader();
    nonces();
    accountKeyParse();
    hubCert();
    return tu::finish("net_unit_test");
}
