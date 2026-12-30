// testdata/game-vectors.txt: frames built by another implementation from a sweep of made-up arguments. For each, the
// decoder must read the arguments back out of the bytes, and the encoder must reproduce the bytes. For 0x07, 0x08
// and 0x6a the canonical rendering must also agree.
#include <fstream>
#include <map>
#include "../messages.h"
#include "testutil.h"

using namespace within::proto;

static uint32_t u32(const std::string& s) { return uint32_t(std::stoul(s)); }

static bool hexDecode(const std::string& s, Bytes& out) {
    out.clear();
    if (s == "-") return true;
    if (s.size() % 2) return false;
    auto nib = [](char c) { return c <= '9' ? c - '0' : (c | 32) - 'a' + 10; };
    for (size_t i = 0; i < s.size(); i += 2) out.push_back(uint8_t(nib(s[i]) << 4 | nib(s[i + 1])));
    return true;
}
static std::string str(const Bytes& b) { return std::string(b.begin(), b.end()); }

template <class T>
static const T* as(const WorldMsg& w) {
    return std::get_if<T>(&w);
}

int main(int argc, char** argv) {
    std::string path = argc > 1 ? argv[1] : "testdata/game-vectors.txt";
    std::ifstream f(path);
    if (!f) return tu::missing(path);
    std::map<std::string, int> n;
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto t = tu::split(line);
        const std::string kind = t[0];
        n[kind]++;
        Bytes body;
        std::string err;
        WorldMsg w;
        if (kind == "3b") {
            const uint32_t major = u32(t[1]), build = u32(t[2]), rc = u32(t[3]), ff = u32(t[4]), md = u32(t[5]);
            CHECK(hexDecode(t[6], body));
            CHECK_MSG(decodeWorld(0x3b, body, w, err), line + " : " + err);
            auto* c = as<ClientCommands>(w);
            if (!c) continue;
            CHECK(c->major == major && c->major2 == major && c->build == build && c->resourceCount == rc &&
                  c->formatFlags == ff);
            CHECK(c->click == ((ff & 4) != 0) && c->dblClick == ((ff & 8) != 0) &&
                  c->hasResources == ((ff & 0x40) == 0));
            CHECK(c->hasMovement == ((ff & 0x80000000u) != 0) && (!c->hasMovement || c->movement == md));
            CHECK(c->label == "Commands" && c->marker == 0xff && c->compat == 490);
            CHECK(encodeWorld(w) == body);
        } else if (kind == "72") {
            Bytes name, hub;
            const uint32_t major = u32(t[2]);
            CHECK(hexDecode(t[1], name) && hexDecode(t[3], hub) && hexDecode(t[4], body));
            CHECK_MSG(decodeWorld(0x72, body, w, err), line + " : " + err);
            auto* c = as<WorldInfo>(w);
            if (!c) continue;
            // the name is a NUL-terminated string on the wire; an interior NUL would end it early
            CHECK(c->name == str(name) && c->hub == str(hub) && c->version == major && c->version2 == major);
            CHECK(c->status == "SR" && c->zeros == Bytes(10, 0) && c->skin == "default" && c->countA == 2 &&
                  c->countB == 2 && c->md5.size() == 32);
            CHECK(encodeWorld(w) == body);
        } else if (kind == "20" || kind == "20s") {
            size_t cells = std::stoul(t[1]);
            CHECK(hexDecode(t[2], body));
            Bytes trailer(body.end() - (kind == "20" ? 10 : 2), body.end());
            CHECK(gridPreambleBody20(cells, trailer) == body);
            TurfGrid g;
            CHECK_MSG(decodeTurfGrid(body, cells, g, err), line + " : " + err);
            CHECK(encodeTurfGrid(g) == body);
            CHECK(g.binds.size() == (kind == "20" ? 1u : 0u));
        } else if (kind == "37") {
            CHECK(hexDecode(t[2], body));
            CHECK_MSG(decodeWorld(0x37, body, w, err), line);
            auto* c = as<Metric37>(w);
            if (!c) continue;
            CHECK(c->a == std::stoul(t[1]) && c->b == c->a && encodeWorld(w) == body);
        } else if (kind == "9c") {
            Bytes text;
            CHECK(hexDecode(t[1], text) && hexDecode(t[2], body));
            CHECK_MSG(decodeWorld(0x9c, body, w, err), line + " : " + err);
            auto* c = as<CommandText>(w);
            if (!c) continue;
            CHECK(c->text == str(text) && encodeWorld(w) == body);
        } else if (kind == "id") {
            CHECK(hexDecode(t[2], body));
            for (uint16_t ty : {uint16_t(0x6e), uint16_t(0x6f)}) {
                CHECK_MSG(decodeWorld(ty, body, w, err), line);
                auto* c = as<IdGone>(w);
                if (!c) continue;
                CHECK(c->id == std::stoul(t[1]) && c->type == ty && encodeWorld(w) == body);
            }
        } else if (kind == "21") {
            CHECK(hexDecode(t[1], body));
            CHECK_MSG(decodeWorld(0x21, body, w, err), line);
            CHECK(encodeWorld(w) == body);
        } else if (kind == "07" || kind == "08" || kind == "6a") {
            uint16_t ty = uint16_t(std::stoul(kind, nullptr, 16));
            CHECK(hexDecode(t[1], body));
            bool ok = decodeWorld(ty, body, w, err);
            if (t[2] == "ERR") {
                CHECK_MSG(!ok, "accepted, must be rejected: " + line);
                continue;
            }
            CHECK_MSG(ok, "rejected, must be accepted (" + err + "): " + line);
            if (!ok) continue;
            std::string c = canonWorld(w);
            CHECK_MSG(c == t[2], "canon differs:\n  want " + t[2] + "\n  got  " + c);
            CHECK_MSG(encodeWorld(w) == body, "re-encode differs: " + line);
        } else {
            CHECK_MSG(false, "unknown vector kind " + kind);
        }
    }
    for (auto& kv : n) std::printf("    %-4s %4d builder outputs\n", kv.first.c_str(), kv.second);
    CHECK(n.size() == 11);
    return tu::finish("game_vectors_test");
}
