// Interpreter tests.
#include <algorithm>
#include <chrono>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <csignal>
#include <ctime>
#include <new>
#include <sys/wait.h>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "core/tests/test.h"
#include "bigstack.h"
#include "guard.h"
#include "icon.h"
#include "interp.h"
#include "memcap.h"
#include "opcodes.h"
#include "program.h"
#include "text.h"
#ifdef WITHIN_HAVE_JPEG
#include "jpeg/jpeg.h"
#endif
#ifdef WITHIN_HAVE_NETCLIENT
#include "netclient/netclient.h"
#endif

using namespace within;

namespace {

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

bool gVirtualTicks = false;     // instructions make the time in a tick, not the clock
vm::NetEngine* gNet = nullptr;  // plugged into every world a test boots

struct Run {
    std::string log;
    size_t liveLists = 0, heldDatums = 0, liveDatums = 0;
    uint64_t defects = 0, tableWalks = 0;
    std::vector<std::string> defectMsgs;
};

// Boots a world and then tears everything down, so the heap counters say what leaked.
Run runWorld(const std::string& name, int64_t ticks = 100000, vm::SecurityLevel security = vm::SecurityLevel::Trusted) {
    Run r;
    std::string path = std::string(WITHIN_VM_DATA) + "/" + name + ".dmb";
    std::string err;
    auto d = dmb::Dmb::load(path, &err);
    if (!d) {
        std::printf("  cannot load %s: %s\n", path.c_str(), err.c_str());
        ++wt::failures();
        return r;
    }
    Heap heap;
    {
        vm::Program prog(heap, *d);
        {
            vm::Interp in(prog);
            in.security = security;
            in.net = gNet;
            if (gVirtualTicks) in.virtualTickClock = true;
            in.logSink = [&](std::string_view s) {
                r.log.append(s);
                r.log += '\n';
            };
            in.boot(ticks);
            r.defects = in.stats.defects;
            r.tableWalks = heap.tableWalks();
            r.defectMsgs = in.defects;
        }
        r.liveLists = heap.liveLists();
        r.heldDatums = heap.heldDatums();
        r.liveDatums = heap.liveDatums();
    }
    return r;
}

std::string foldMs(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size();) {
        if (s.compare(i, 3, "ms=") == 0 && i + 3 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 3]))) {
            out += "ms=N";
            i += 3;
            while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.')) ++i;
            continue;
        }
        out += s[i++];
    }
    return out;
}

std::string firstDiff(const std::string& wantRaw, const std::string& gotRaw, const char* ignorePrefix = nullptr) {
    std::string want = foldMs(wantRaw), got = foldMs(gotRaw);
    if (ignorePrefix) {  // lines the engine is known to differ on, named by the caller ('|' separates prefixes)
        std::vector<std::string> prefixes;
        for (size_t at = 0; at <= std::strlen(ignorePrefix);) {
            size_t bar = std::string(ignorePrefix).find('|', at);
            if (bar == std::string::npos) bar = std::strlen(ignorePrefix);
            prefixes.emplace_back(ignorePrefix + at, bar - at);
            at = bar + 1;
        }
        auto drop = [&](std::string& t) {
            std::istringstream in(t);
            std::string line, out;
            while (std::getline(in, line)) {
                bool skip = false;
                for (const std::string& p : prefixes) skip = skip || line.compare(0, p.size(), p) == 0;
                if (!skip) out += line + "\n";
            }
            t = out;
        };
        drop(want);
        drop(got);
    }
    std::istringstream a(want), b(got);
    std::string x, y;
    int line = 0;
    while (true) {
        bool ha = static_cast<bool>(std::getline(a, x)), hb = static_cast<bool>(std::getline(b, y));
        ++line;
        if (!ha && !hb) return "";
        if (ha != hb || x != y) {
            return "line " + std::to_string(line) + "\n    stock : " + (ha ? x : "<end>") +
                   "\n    within: " + (hb ? y : "<end>");
        }
    }
}

// `survivors`: datums that stay alive on purpose (a Del() that never reaches `..()` keeps its object).
void world(const char* name, size_t survivors = 0, const char* ignorePrefix = nullptr, bool leakCheck = true,
           const char* expectedExt = ".expected") {
    Run r = runWorld(name);
    std::string want = slurp(std::string(WITHIN_VM_DATA) + "/" + name + expectedExt);
    std::string d = firstDiff(want, r.log, ignorePrefix);
    if (!d.empty()) {
        std::printf("  %s differs from stock at %s\n", name, d.c_str());
        ++wt::failures();
    }
    for (const auto& m : r.defectMsgs) std::printf("  %s: vm defect: %s\n", name, m.c_str());
    CHECK_EQ(r.defects, uint64_t(0));
    if (!leakCheck) return;
    if (r.liveLists || r.heldDatums != survivors || r.liveDatums != survivors)
        std::printf("  %s leaked: lists=%zu datums held=%zu live=%zu (expected %zu)\n", name, r.liveLists, r.heldDatums,
                    r.liveDatums, survivors);
    CHECK_EQ(r.liveLists, size_t(0));
    CHECK_EQ(r.heldDatums, survivors);
    CHECK_EQ(r.liveDatums, survivors);
}

#ifdef WITHIN_HAVE_NETCLIENT
class Loopback {
public:
    explicit Loopback(void (*serve)(int)) : serve_(serve) {
        fd_ = ::socket(AF_INET, SOCK_STREAM, 0);
        int one = 1;
        setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (::bind(fd_, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || ::listen(fd_, 16) != 0) {
            std::printf("  loopback server: cannot listen\n");
            ++wt::failures();
            return;
        }
        socklen_t n = sizeof a;
        getsockname(fd_, reinterpret_cast<sockaddr*>(&a), &n);
        port_ = ntohs(a.sin_port);
        th_ = std::thread([this] {
            for (;;) {
                int c = ::accept(fd_, nullptr, nullptr);
                if (c < 0) return;
                std::thread([this, c] {
                    serve_(c);
                    ::close(c);
                }).detach();
            }
        });
    }
    ~Loopback() {
        ::shutdown(fd_, SHUT_RDWR);
        ::close(fd_);
        if (th_.joinable()) th_.join();
    }
    uint16_t port() const { return port_; }

private:
    void (*serve_)(int);
    int fd_ = -1;
    uint16_t port_ = 0;
    std::thread th_;
};

void sendAll(int fd, const std::string& d) {
    for (size_t off = 0; off < d.size();) {
        ssize_t n = ::send(fd, d.data() + off, d.size() - off, MSG_NOSIGNAL);
        if (n <= 0) return;
        off += size_t(n);
    }
}

std::string httpAnswer(const std::string& request) {
    size_t sp = request.find(' ');
    std::string path = request.substr(sp + 1, request.find(' ', sp + 1) - sp - 1);
    path = path.substr(0, path.find('?'));
    auto header = [&](const char* name) {
        size_t at = request.find(std::string("\r\n") + name + ": ");
        if (at == std::string::npos) return std::string("None");
        at += std::strlen(name) + 4;
        return request.substr(at, request.find("\r\n", at) - at);
    };
    using H = std::vector<std::pair<std::string, std::string>>;
    int code = 200;
    std::string reason = "OK", body = "default";
    H hdr;
    if (path == "/hit")
        body = "hello world", hdr = {{"Content-Type", "text/plain"}, {"X-Test", "abc"}};
    else if (path == "/empty")
        body = "";
    else if (path == "/404")
        code = 404, reason = "Not Found", body = "nope body";
    else if (path == "/500")
        code = 500, reason = "Internal Server Error", body = "boom";
    else if (path == "/204")
        code = 204, reason = "No Content", body = "";
    else if (path == "/redir")
        code = 302, reason = "Found", body = "moved", hdr = {{"Location", "/hit"}};
    else if (path == "/redir2")
        code = 301, reason = "Moved Permanently", body = "moved", hdr = {{"Location", "/redir"}};
    else if (path == "/redir3")
        code = 302, reason = "Found", body = "m3",
        hdr = {{"Location", "/redir2"}, {"Set-Cookie", "a=1"}, {"Set-Cookie", "b=2"}};
    else if (path == "/dup")
        body = "d", hdr = {{"Set-Cookie", "a=1"}, {"Set-Cookie", "b=2"}, {"X-A", "1"}, {"x-a", "2"}};
    else if (path == "/html")
        body = "<b>x</b>", hdr = {{"Content-Type", "text/html"}};
    else if (path == "/json")
        body = "{}", hdr = {{"Content-Type", "application/json"}};
    else if (path == "/css")
        body = "a{}", hdr = {{"Content-Type", "text/css"}};
    else if (path == "/x.png")
        body = "PNGX", hdr = {{"Content-Type", "image/png"}};
    else if (path == "/t.dat")
        body = "td", hdr = {{"Content-Type", "text/plain"}};
    else if (path == "/file.txt")
        body = "ft";
    else if (path == "/trail/")
        body = "tr";
    else if (path == "/loop")
        code = 302, reason = "Found", body = "", hdr = {{"Location", "/loop"}};
    else if (path == "/echo")
        body = "m=" + request.substr(0, sp) + " ua=" + header("User-Agent") + " accept=" + header("Accept") +
               " auth=" + header("Authorization") + " len=" + header("Content-Length");
    std::string out = "HTTP/1.1 " + std::to_string(code) + " " + reason +
                      "\r\nServer: test\r\nDate: Thu, 01 Jan 1970 00:00:00 GMT\r\n";
    for (auto& kv : hdr) out += kv.first + ": " + kv.second + "\r\n";
    return out + "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
}

void serveHttp(int fd) {
    std::string req;
    char buf[4096];
    while (req.find("\r\n\r\n") == std::string::npos) {
        ssize_t n = ::recv(fd, buf, sizeof buf, 0);
        if (n <= 0) return;
        req.append(buf, size_t(n));
        if (!std::isalpha(static_cast<unsigned char>(req[0]))) return;  // a TLS hello: the python server drops it too
    }
    sendAll(fd, httpAnswer(req));
}

void serveTopic(int fd) {
    std::string in;
    char buf[4096];
    for (;;) {
        while (in.size() < 4 || in.size() < 4 + ((size_t(uint8_t(in[2])) << 8) | uint8_t(in[3]))) {
            ssize_t n = ::recv(fd, buf, sizeof buf, 0);
            if (n <= 0) return;
            in.append(buf, size_t(n));
        }
        size_t len = (size_t(uint8_t(in[2])) << 8) | uint8_t(in[3]);
        std::string t = in.substr(9, len >= 6 ? len - 6 : 0);
        in.erase(0, 4 + len);
        std::string body;
        if (t == "str")
            body = std::string("\x06hello\0", 7);
        else if (t == "num")
            body = std::string("*\x00\x00(B", 5);
        else if (t == "float")
            body = std::string("*\x00\x00`@", 5);
        else if (t == "list" || t == "null")
            body = std::string("\0", 1);
        else if (t == "big")
            body = std::string("\x06x\0", 3);
        else
            body = std::string("\x06", 1) + "echo:" + t + std::string("\0", 1);
        std::string frame("\x00\x83", 2);
        frame += char(body.size() >> 8);
        frame += char(body.size() & 255);
        sendAll(fd, frame + body);
    }
}
#endif

}  // namespace

TEST(icon_cell_packs_and_unpacks_losslessly) {
    for (int colours : {1, 2, 3, 4, 5, 16, 17, 200, 256, 300}) {
        vm::icon::Cell c(32, 32);
        std::vector<uint8_t> want(32 * 32 * 4);
        for (size_t i = 0; i < 32 * 32; ++i) {
            uint32_t k = uint32_t((i * 7 + i / 13) % size_t(colours));
            uint8_t px[4] = {uint8_t(k), uint8_t(k >> 8), uint8_t(k * 5), uint8_t(255)};
            std::memcpy(&want[i * 4], px, 4);
        }
        c.pixels() = want;
        c.pack();
        bool packed = colours <= 256;
        CHECK((c.heapBytes() < 32 * 32 * 4) == packed);
        CHECK(c.pixels() == want);        // unpacks
        CHECK(c.at(1, 32).r == want[0]);  // y is top-down in storage, bottom-up to DM
        vm::icon::Cell copy(c);           // a copy of a hot cell is hot, and packs with the rest
        vm::icon::Cell::packHot();
        CHECK(copy.pixels() == want);
        vm::icon::Cell moved(std::move(copy));
        vm::icon::Cell::packHot();
        CHECK(moved.pixels() == want);
        c.set(1, 1, {1, 2, 3, 4});
        vm::icon::Cell::packHot();
        CHECK(c.at(1, 1).b == 3);
        vm::icon::Cell::packHot();
        if (c.heapBytes() <
            32 * 32 * 4) {  // a read leaves the packed form in place: dropping the raw pixels is not a recompression
            uint64_t before = vm::icon::Cell::packs;
            const vm::icon::Cell& ro = c;
            CHECK(ro.at(1, 1).b == 3);
            vm::icon::Cell::packHot();
            CHECK_EQ(vm::icon::Cell::packs, before);
            CHECK(c.heapBytes() < 32 * 32 * 4);
            CHECK(ro.at(1, 1).b == 3);
        }
        vm::icon::Cell::packHot();
    }
}

// Empty lists a var starts with are made on first read.
TEST(pending_lists_keep_the_ids_they_always_had) { world("errors/mem_pending_lists", 0, nullptr, true, ".before"); }

TEST(number_format_matches_printf_g) {
    CHECK_EQ(vm::formatNum(5), std::string("5"));
    CHECK_EQ(vm::formatNum(-3), std::string("-3"));
    CHECK_EQ(vm::formatNum(0.5f), std::string("0.5"));
    CHECK_EQ(vm::formatNum(1.0f / 3.0f), std::string("0.333333"));
    CHECK_EQ(vm::formatNum(123456789.0f), std::string("1.23457e+08"));
    CHECK_EQ(vm::formatNum(16777216.0f), std::string("16777216"));
    CHECK_EQ(vm::formatNum(1e20f), std::string("1e+20"));
    CHECK_EQ(vm::formatNum(1234567.0f), std::string("1234567"));
}

TEST(registry_refuses_a_double_registration) {
    vm::Interp::initRegistry();
    bool threw = false;
    try {
        vm::Interp::registerOp(0x3e, [](vm::Interp&, vm::Frame&, const vm::Ins&) { return vm::Status::Ok; }, "dup");
    } catch (const std::logic_error&) { threw = true; }
    CHECK(threw);
}

TEST(registry_covers_the_stock_corpus_opcodes) {
    vm::Interp::initRegistry();
    for (int op : {0x00, 0x02, 0x04, 0x0d, 0x12, 0x30, 0x33, 0x34, 0x3e, 0x50, 0x60, 0x6d, 0x6e, 0x6f,
                   0x98, 0x99, 0xa9, 0xac, 0xb3, 0xb4, 0xd9, 0xf8, 0x2a, 0x19, 0x52, 0x53, 0x71})
        CHECK(vm::Interp::dispatched(static_cast<uint16_t>(op)));
    CHECK(!vm::Interp::dispatched(vm::kOpUnknown));
}

// Ends the tests with the name of what it guards, once that has used up so much CPU time.
class RunawayLimit {
public:
    RunawayLimit(const std::string& what, int seconds) {
        std::snprintf(text_, sizeof text_, "FAIL %s runs on without end\n", what.c_str());
        std::fflush(stdout);
        std::signal(SIGPROF, [](int) {
            [[maybe_unused]] const ssize_t n = write(STDOUT_FILENO, text_, std::strlen(text_));
            _exit(1);
        });
        arm(seconds);
    }
    ~RunawayLimit() {
        arm(0);
        std::signal(SIGPROF, SIG_DFL);
    }

private:
    static void arm(int seconds) {
        const itimerval t{{0, 0}, {seconds, 0}};
        setitimer(ITIMER_PROF, &t, nullptr);
    }
    static inline char text_[160];
};

// Altered bytes in compiled code: the worlds run on, or fault, and nothing of the server's own is touched.
TEST(altered_code_runs_without_a_crash) {
    uint64_t rng = 0x9e3779b97f4a7c15ull;
    const auto next = [&](size_t n) {
        rng ^= rng << 13;
        rng ^= rng >> 7;
        rng ^= rng << 17;
        return size_t(rng % n);
    };
    int ran = 0;
    for (const char* name :
         {"lists/langalist", "calls/langcalls", "lists/langlists", "language/langmisc", "calls/langverbcall",
          "lists/lists", "contents/langcontents", "lifetime/del", "scheduling/sched", "language/langpointers"}) {
        const std::string whole = slurp(std::string(WITHIN_VM_DATA) + "/" + name + ".dmb");
        const std::vector<uint8_t> bytes(whole.begin(), whole.end());
        std::string err;
        std::vector<size_t> words;  // where each word of code is in the file
        if (const auto d = dmb::Dmb::parseOwned(std::vector<uint8_t>(bytes), &err))
            for (const auto& p : d->procs)
                for (size_t k = 0; k + 1 < p.bcLen; k += 2) words.push_back(p.bcOff + k);
        CHECK(!words.empty());
        if (words.empty()) continue;
        for (int m = 0; m < 40; ++m) {
            std::vector<uint8_t> v = bytes;
            for (size_t flips = 1 + next(3); flips-- > 0;) {
                const size_t at = words[next(words.size())], from = words[next(words.size())];
                switch (next(3)) {
                    case 0: v[at + next(2)] ^= uint8_t(1 + next(255)); break;
                    case 1: v[at] = bytes[from], v[at + 1] = bytes[from + 1]; break;     // another place's word
                    default: v[at] = uint8_t(0xc0 + next(64)), v[at + 1] = 0xff; break;  // the tag of a var-ref
                }
            }
            const auto d = dmb::Dmb::parseOwned(std::move(v), &err);
            if (!d) continue;
            Heap heap;
            vm::Program prog(heap, *d);
            vm::Interp in(prog);  // -ultrasafe: altered code opens no file and calls no library
            in.virtualTickClock = true;
            in.logSink = [](std::string_view) {};
            const RunawayLimit limit(
                "altered_code_runs_without_a_crash: " + std::string(name) + ", change " + std::to_string(m), 10);
            in.boot(200);
            ++ran;
        }
    }
    CHECK(ran > 300);
}

TEST(world_arith) { world("language/arith"); }
TEST(world_text) { world("text/text"); }
TEST(world_atom_appearance) { world("appearance/atomappearance"); }
// overlays/underlays: one list per atom to DM (own identity, copies by value), however the storage is shared.
TEST(world_overlay_lists_are_per_atom) { world("appearance/overlayshare"); }
// shared entries under del() sweeps, private copies, vis_contents members and teardown; expected = per-atom-list output
TEST(world_shared_overlays_survive_sweeps_and_teardown) { world("appearance/overlaysweep"); }
TEST(world_json_pretty) { world("text/jsonpretty"); }
TEST(world_reciprocal) { world("language/reciprocal"); }
TEST(world_replacetext_char) { world("text/replacechar"); }
TEST(world_replacetext_non_text) { world("text/replacenon"); }
// One search after another gives what a search from the start would, and reads the text once.
TEST(replacetext_reads_the_text_once) {
    const std::string set = "aAbB\n";
    uint32_t seed = 7;
    auto pick = [&](size_t n) { return size_t((seed = seed * 1103515245u + 12345u) >> 16) % n; };
    for (int round = 0; round < 3000; ++round) {
        std::string h, nd;
        for (size_t k = pick(40); k; --k) h += set[pick(set.size())];
        for (size_t k = 1 + pick(3); k; --k) nd += set[pick(set.size())];
        if (round % 5 == 0) h += "\xc3\xa9" + nd;
        vm::FoldFinder fold(h, nd);
        for (size_t at = 0, len = 0;; at += len) {
            size_t want = at;
            while (want + nd.size() <= h.size() && !vm::sameFold(std::string_view(h).substr(want, nd.size()), nd))
                ++want;
            if (want + nd.size() > h.size()) want = std::string::npos;
            at = fold.next(at, len);
            CHECK_EQ(at, want);
            if (at != want || at == std::string::npos) break;
        }
    }
    std::string text;
    for (int k = 0; k < 100000; ++k)
        text += "every line of a long text ends in the same way, whatever is in it before that\n";
    const auto t0 = std::chrono::steady_clock::now();
    vm::FoldFinder fold(text, "\n");
    size_t found = 0, len = 0;
    for (size_t at = 0; (at = fold.next(at, len)) != std::string::npos; at += len) ++found;
    CHECK_EQ(found, size_t(100000));
    CHECK(std::chrono::steady_clock::now() - t0 <
          std::chrono::seconds(2));  // from the start each time takes far longer
}
TEST(world_icon_saved) { world("graphics/icon_saved"); }
TEST(world_spantext) {
    world("text/spantext");
    world("text/spantext_char");
}
// the list table is found by its count word at a fixed distance past the string table; in these two
// layouts an earlier coincidental count-and-walk match read /exception without its name var
TEST(world_dmb_list_table_start) {
    world("loader/dmb_listtable_start");
    world("loader/dmb_listtable_q1");
}
TEST(world_alist) { world("lists/alist"); }
TEST(world_alist_order) { world("lists/alistorder"); }
// mobs stay in world.contents, so the leak check does not apply
TEST(world_mob_types) { world("types/mobtypes", 0, nullptr, false); }
TEST(world_values_ops) { world("language/valuesops"); }
TEST(world_values_ops_edges) { world("language/valuesedge"); }
TEST(world_register_across_null_conditional_args) { world("calls/nullcond"); }
TEST(world_member_call_after_skipped_compound) { world("calls/chainreg"); }
TEST(world_call_on_a_non_datum) { world("calls/callrecv"); }
TEST(world_filters_list) { world("appearance/filters"); }
TEST(world_filters_assign) { world("appearance/filtersassign"); }
TEST(world_initial_through_register) { world("calls/initialreg"); }
TEST(world_astype) { world("types/astype"); }
TEST(world_locate_ref) { world("types/locate_ref"); }
TEST(world_lang_order) { world("language/langorder", 0, nullptr, false); }
TEST(world_lang_operators) { world("language/langops", 0, nullptr, false); }
TEST(world_lang_lists) { world("lists/langlists", 0, nullptr, false); }
TEST(world_lang_contents) { world("contents/langcontents", 0, nullptr, false); }
TEST(contents_order_match_stock) { world("contents/contents_order", 0, nullptr, false); }
TEST(contents_order_moves_match_stock) { world("contents/contents_order_moves", 0, nullptr, false); }
TEST(const_paths_match_stock) { world("types/const_paths", 0, nullptr, false); }
TEST(const_procpaths_match_stock) { world("types/const_procpaths", 0, nullptr, false); }
TEST(const_procpaths_own_match_stock) { world("types/const_procpaths_own", 0, nullptr, false); }
TEST(const_editpaths_match_stock) { world("types/const_editpaths", 0, nullptr, false); }
TEST(const_editpath_ref_match_stock) { world("types/const_editpath_ref", 0, nullptr, false); }
TEST(typetransform_match_stock) { world("appearance/typetransform", 0, nullptr, false); }
TEST(move_usr_match_stock) { world("movement/move_usr", 0, nullptr, false); }
TEST(move_crossed_match_stock) { world("movement/move_crossed", 0, nullptr, false); }
TEST(area_adopts_turf_match_stock) { world("contents/area_adopts_turf", 0, nullptr, false); }
TEST(spawn_leaves_loop_match_stock) { world("scheduling/spawn_leaves_loop", 0, nullptr, false); }
TEST(del_contents_match_stock) { world("contents/del_contents", 0, nullptr, false); }
TEST(icon_unreadable_match_stock) { world("graphics/icon_unreadable", 0, "BUG: ", false); }
TEST(world_lang_alist) { world("lists/langalist", 0, nullptr, false); }
TEST(world_lang_calls) { world("calls/langcalls", 0, nullptr, false); }
// A caller waits for a proc named by path only when its arguments come as a list.
TEST(world_call_by_path_does_not_wait) { world("calls/callnowait", 0, nullptr, false); }
TEST(world_lang_call_by_path) { world("calls/langcallpath", 0, nullptr, false); }
TEST(world_lang_verbs) { world("calls/langverbs", 0, nullptr, false); }
TEST(world_lang_verb_calls) { world("calls/langverbcall", 0, nullptr, false); }
TEST(world_lang_verbs_granted) { world("calls/langgrant", 0, nullptr, false); }
TEST(world_lang_granted_verb_calls) { world("calls/langgrantcall", 0, nullptr, false); }
TEST(world_lang_verbs_order) { world("calls/langgrantlist", 0, nullptr, false); }
TEST(world_lang_pointers) { world("language/langpointers", 0, nullptr, false); }
TEST(world_lang_newlist) { world("lists/langnewlist", 0, nullptr, false); }
TEST(world_lang_type_transform) { world("language/langtransform", 0, nullptr, false); }
TEST(world_lang_callee) { world("calls/langcallee", 0, nullptr, false); }
TEST(world_lang_misc) { world("language/langmisc", 0, nullptr, false); }
TEST(world_ref_and_type_per_kind) { world("errors/reftype", 0, nullptr, false); }
TEST(world_locate_ptr) { world("types/locate_ptr"); }
TEST(world_type_path_reads_and_register_restore) { world("types/typeinitial"); }
TEST(world_config_and_system_type) {
    setenv("WITHIN_TEST_SET", "hello", 1);
    setenv("WITHIN_TEST_EMPTY", "", 1);
    unsetenv("WITHIN_TEST_UNSET");
    world("world/worldcfg");
}
TEST(generator_division) { world("language/gen_divide"); }
#ifdef WITHIN_HAVE_JPEG
TEST(jpeg_read_pixels) {
    jpeg::install();
    // A failed decode must leave the VM usable for the next icon.
    const uint8_t header[] = {0xff, 0xd8};
    vm::icon::Data image;
    CHECK(!vm::icon::parse(header, image));
    CHECK(image.states.empty());
    world("graphics/jpeg_pixels");
}
#endif
TEST(world_lists) { world("lists/lists"); }
TEST(world_iterator_delete) { world("lists/iterator_delete"); }
TEST(world_control) { world("language/control"); }
TEST(instructions_taken_together_match_stock) { world("language/fused"); }
TEST(an_assignment_through_a_null_leaves_no_operand) { world("language/nullassign", 0, nullptr, false); }
// Its turfs, their area and a mob are there at the end.
TEST(a_call_or_var_met_by_one_thing_after_another_matches_stock) { world("language/callsites", 0, nullptr, false); }
TEST(range_loop_bounds_match_stock) { world("language/range_bounds"); }
// Compiled code with words changed, so that a loop's test finds something else than numbers.
TEST(range_loop_reads_other_operands_as_stock) {
    world("language/range_altered", 0, nullptr, false);
    world("contents/altered_loop", 0, nullptr, false);
}
TEST(world_calls) { world("calls/calls"); }
TEST(world_errors) { world("errors/errors"); }

// A compiled /world/Error() receives the runtime errors, with source lines from a DEBUG build; reading a var of
// text or a number is an error.
TEST(world_error_proc_matches_stock) { world("world/world_error", 0, nullptr, false); }

TEST(turn_cuts_the_angle_to_a_multiple_of_45) { world("movement/turn_angles", 0, nullptr, false); }

// /vector arithmetic, len and size, text and procs.
TEST(vector_ops_match_stock) { world("language/vector_ops", 0, nullptr, false); }

// animate(): `tag` names the animation, not the atom's tag, and a name that is not an animation parameter or animatable
// var is `bad arg name`. \ref of a type path is distinct per path.
TEST(animate_tag_is_not_the_tag_var) { world("graphics/animate_tag", 0, nullptr, false); }
TEST(animate_accepts_only_animatable_args) { world("graphics/animate_args", 0, nullptr, false); }
TEST(ref_of_a_type_path_is_distinct) { world("errors/ref_typepath", 0, nullptr, false); }

// &a.v leaves a in the receiver register.
TEST(address_of_a_field_keeps_the_receiver) { world("types/pointer_receiver", 0, nullptr, false); }

// locate("[tag]"): the bracketed text finds a tagged datum.
TEST(locate_finds_a_bracketed_tag) { world("types/locate_tagref", 0, nullptr, false); }

// in and locate() in an atom, an area included.
TEST(in_an_atom_matches_stock) { world("contents/area_in", 0, nullptr, false); }

// spawn() a whole tick or more in the past runs the body at once until it sleeps: nested, around sleep(0) and
// sleep(-1), a blocking call, a fault (the trace runs on into the caller's stack), the threshold at two tick_lags.
TEST(spawn_in_the_past_runs_at_once) { world("scheduling/spawn_now", 0, nullptr, false); }

// /world/New runs before what global init and map loading queued; a map atom's spawn(-1) runs during the load.
TEST(world_new_runs_before_map_load_tasks) { world("boot/boot_order", 0, nullptr, false); }

TEST(world_sched) { world("scheduling/sched"); }
TEST(world_del) { world("lifetime/del", 1); }
TEST(del_clears_every_reference_as_stock) { world("lifetime/delholds", 0, nullptr, false); }
// What the deletion of an object ends: the procs it is the src of, one at a time, and `usr` where it names the object.
TEST(procs_of_a_deleted_src_end_as_in_stock) {
    for (const char* n : {"waiting", "running", "order", "statements", "callees", "contents", "del", "reads", "dels",
                          "holders", "registers", "receivers", "byname", "byname2", "mix1", "mix2"})
        world((std::string("lifetime/srcgone_") + n).c_str(), 0, nullptr, false);
}
TEST(usr_reads_null_after_the_mob_is_deleted) { world("lifetime/usrgone", 0, nullptr, false); }
TEST(a_smaller_map_deletes_what_it_cuts_off_as_stock_does) {
    for (const char* n : {"order", "del", "meanwhile", "refs", "late", "running", "vis"})
        world((std::string("world/cut_") + n).c_str(), 0, nullptr, false);
}
TEST(world_sched2) { world("scheduling/sched2"); }
TEST(world_deep) { world("language/deep"); }
TEST(world_ops2) { world("language/ops2"); }
TEST(operators_on_every_pair_of_kinds_match_stock) { world("language/operators", 0, nullptr, false); }

// Named arguments bind by parameter name, which the loader's var tables deliver.
TEST(world_named_args) { world("calls/named"); }

// One access or call site that receivers of many types go through, twice: what a site keeps from one must not show on the
// next.
TEST(var_sites_of_many_types_match_stock) { world("types/varsites", 0, nullptr, false); }
TEST(compound_sites_of_many_types_match_stock) { world("types/compoundsites", 0, nullptr, false); }
TEST(call_sites_of_many_types_match_stock) { world("calls/callsites", 0, nullptr, false); }

// istype() tells by the types' numbers what a walk up the parents tells, for every pair of types.
TEST(type_numbers_match_the_parents) {
    world("types/istypes", 0, nullptr, false);
    for (const char* name : {"types/istypes", "types/varsites", "language/ops2", "lifetime/del"}) {
        const auto d = dmb::Dmb::load(std::string(WITHIN_VM_DATA) + "/" + name + ".dmb", nullptr);
        CHECK(d != nullptr);
        if (!d) continue;
        Heap heap;
        vm::Program prog(heap, *d);
        int wrong = 0;
        for (int a = -1; a <= prog.typeCount(); ++a)
            for (int b = -1; b <= prog.typeCount(); ++b) {
                bool below = false;
                for (int t = a < prog.typeCount() ? a : -1; t >= 0 && !below; t = prog.types[size_t(t)]->parent)
                    below = t == b;
                wrong += below != prog.isA(a, b);
            }
        CHECK_EQ(wrong, 0);
    }
}

// Reference counts, deletion, lists and the object model.
TEST(oracle_p1_refcount_and_del) { world("lifetime/oracle_p1", 0, nullptr, false); }
// Differs on one line: the third reuse of two freed string ids ("N").
TEST(oracle_p2_release_order) { world("lifetime/oracle_p2", 0, "4 N ", false); }
// What a proc still holds when it ends: its locals, the receiver register, its arguments, each last to first.
TEST(frame_release_order_matches_stock) { world("lifetime/framerelease"); }
// The same after a runtime error, whose caller gets what `.` held.
TEST(fault_release_order_matches_stock) { world("lifetime/faultrelease"); }
TEST(oracle_p3_var_order_and_native_move) { world("lifetime/oracle_p3", 0, nullptr, false); }
TEST(oracle_p4_list_associations) { world("lifetime/oracle_p4"); }
TEST(contrast_var_release_order_is_by_name_id) {
    world("lifetime/contrast_q1");
    world("lifetime/contrast_q2");
}
TEST(contrast_runtime_string_ids) {
    world("lifetime/contrast_q5");
    world("lifetime/contrast_q11");
}
TEST(contrast_first_wake_after_tick_five_takes_a_string_id) {
    world("lifetime/contrast_q10");
    world("lifetime/contrast_q12");
    world("lifetime/contrast_q13");
    world("lifetime/contrast_q14");
}

TEST(contrast_association_order_is_descending_key_id_and_object_ids_reuse_lifo) { world("lifetime/contrast_q17"); }

TEST(contrast_move_contents_and_sight_match_stock) {
    world("lifetime/contrast_q18", 0, nullptr, false);
    world("lifetime/contrast_q19", 0, nullptr, false);
}

TEST(stdlib_builtins_match_stock) {
    world("language/stdlib_types");
    world("language/stdlib_text");
    world("language/stdlib_misc");
    world("language/stdlib_addrof", 0, nullptr, false);
    world("visibility/sight_shadow", 0, nullptr, false);  // the view() visibility rule, one wall at a time
}

// view(), range(), viewers(), hearers() and their o-forms: random walls, light, invisibility and sight flags, and
// centres that are inside something.
TEST(sight_family_matches_stock) {
    world("visibility/sight_maps", 0, nullptr, false);
    world("visibility/sight_light", 0, nullptr, false);
    world("visibility/sight_inside", 0, nullptr, false);
}

TEST(boot_dir_writes_are_coerced_as_stock_does) {
    world("boot/boot_dir_write");
    world("boot/boot_dir_write2", 0, nullptr, false);  // its area is never freed
    world("boot/boot_dir_write3", 0, nullptr, false);
    world("boot/boot_dir_border");
}
TEST(boot_vars_store_reaches_the_var_and_statics_are_shared) { world("boot/boot_vars_write"); }
TEST(boot_istype_list_and_arglist) { world("boot/boot_istype_list_arglist"); }
TEST(boot_typesof_proc_paths_feed_call) {
    world("boot/boot_typesof_proc_paths");
    world("boot/boot_call_each_proc");
}
TEST(boot_trace_arguments_are_typed) { world("boot/boot_trace_arg_text", 0, nullptr, false); }
TEST(boot_image_lists_are_lazy_like_an_atom_s) { world("boot/boot_image_lists"); }
TEST(boot_call_by_name_matches_display_names) { world("boot/boot_call_by_name"); }
// call(obj, "name") and hascall() by display name or path leaf, verbs first.
TEST(call_by_name_matches_display_name_or_leaf) { world("calls/callbyname", 0, nullptr, false); }
TEST(boot_type_path_parent_type) { world("boot/boot_type_parent_type"); }
TEST(boot_bare_call_after_member_access) { world("boot/boot_bare_call_receiver"); }
TEST(boot_elem_assign_leaves_no_receiver) { world("boot/boot_elem_assign_receiver"); }
TEST(boot_list_set_operators_keep_assoc) { world("boot/boot_list_and_keeps_assoc"); }
TEST(boot_initial_of_unrelated_path_is_null) { world("boot/boot_initial_unrelated_path"); }
TEST(boot_bare_call_ignores_a_chain_receiver_an_explicit_call_has_replaced) { world("boot/boot_receiver_register"); }
TEST(boot_icon_in_overlays_reads_back_as_an_image) { world("boot/boot_overlay_icon_image"); }
TEST(boot_savefile_index_read_as_a_value) { world("boot/boot_savefile_index_value"); }
TEST(boot_bare_field_of_a_null_src_raises) { world("boot/boot_bare_field_null_src"); }
TEST(boot_global_initialisers_see_the_map_before_any_New) { world("boot/boot_global_init_map", 0, nullptr, false); }
TEST(boot_movable_put_in_an_area_asks_each_turf_to_let_it_enter) {
    world("boot/boot_area_enter_placement", 0, nullptr, false);
}
TEST(boot_movable_put_in_an_area_lands_on_its_first_turf) { world("boot/boot_area_first_turf", 0, nullptr, false); }
TEST(boot_placed_movable_new_receives_its_loc) { world("boot/boot_new_loc_arg", 0, nullptr, false); }
TEST(boot_map_overrides_that_build_lists_are_applied) { world("boot/boot_map_override_lists", 0, nullptr, false); }
// What the file holds: maps with more things than cells and than a 16-bit count, or with none; the world's own procs on
// the engine's types; the lists types start with.
TEST(load_map_with_more_things_than_cells) { world("loader/load_crowded_map", 0, nullptr, false); }
TEST(load_map_with_more_things_than_16_bits_count) { world("loader/load_many_objects", 0, nullptr, false); }
TEST(load_map_without_things) { world("loader/load_bare_map", 0, nullptr, false); }
TEST(load_world_without_a_map) { world("loader/load_no_map", 0, nullptr, false); }
TEST(load_procs_on_types_of_the_engine) { world("loader/load_engine_type_procs", 0, nullptr, false); }
TEST(load_lists_that_types_start_with) {
    world("loader/load_start_lists", 0, nullptr, false);
    world("loader/load_lists_after_procs", 0, nullptr, false);
}
// get_step walks UP and DOWN between z-levels.
TEST(boot_get_step_moves_along_z) { world("boot/boot_get_step_z", 0, nullptr, false); }
TEST(boot_a_loop_that_never_yields_is_moved_to_the_background) {
    world("boot/boot_loop_check", 0, nullptr, false);
    world("boot/boot_loop_rule", 0, nullptr, false);
}
TEST(boot_a_world_compiled_with_loop_checks_off_is_not_checked) { world("boot/boot_loop_checks_off"); }
TEST(boot_the_tick_time_model_matches_stock) {
    gVirtualTicks = true;
    world("boot/boot_tick_model", 0, nullptr, false);
    world("scheduling/sleep_round_9", 0, nullptr, false);
    world("scheduling/sleep_round_33", 0, nullptr, false);
    world("scheduling/sleep_round_4", 0, nullptr, false);
    gVirtualTicks = false;
}
TEST(spawn_and_sleep_share_one_fifo_as_in_stock) {
    world("scheduling/fifo_boot", 0, nullptr, false);
    world("scheduling/fifo_all", 0, nullptr, false);
    world("scheduling/fifo_round", 0, nullptr, false);
}
// world.time counts ticks: none runs while /world/New blocks, sleep(0) before the first tick starts tick 1, and an
// overrun is one tick; timeofday and realtime are the wall clock.
TEST(boot_world_time_is_ticks_and_timeofday_is_the_wall) {
    gVirtualTicks = true;
    world("boot/boot_time_clock", 0, "timeofday has 1/16 ds steps", false);
    gVirtualTicks = false;
}

// step() and step_towards() call the atom's Move override; a never-assigned `transform` reads a fresh
// identity matrix; `icon +=` on an /icon object and on an icon file (a nameless icon comes back); resource-typed var
// defaults and file literals carry their file name.
TEST(parity_woken_task_depth_restarts) { world("boot/boot_waitfor_depth", 0, nullptr, false); }
// A waitfor = 0 call keeps the caller's usr.
TEST(parity_waitfor_call_keeps_usr) { world("boot/boot_waitfor_usr"); }
TEST(parity_savefile_dir_is_a_list) { world("boot/boot_savefile_dir"); }
TEST(savefile_cycles_and_depth) { world("savefiles/savefile_cycles", 0, nullptr, false); }
TEST(savefile_format_matches_stock) { world("savefiles/stock_savefile", 0, nullptr, false); }
TEST(savefile_hostile_input) { world("savefiles/savefile_hostile", 0, nullptr, false); }

TEST(text_procs_match_stock) { world("text/stock_text", 0, nullptr, false); }
TEST(pronouns_and_one_value_matrices_match_stock) { world("text/text_subject", 0, nullptr, false); }
TEST(worn_colour_matches_stock) { world("appearance/color_worn", 0, nullptr, false); }
TEST(objects_with_their_own_text_match_stock) { world("text/text_operator", 0, nullptr, false); }
TEST(math_vector_matrix_match_stock) { world("language/stock_math", 0, nullptr, false); }
TEST(bounds_pixloc_and_del_of_containers_match_stock) { world("movement/stock_bounds", 0, nullptr, false); }
// Loops over view(), oview(), range() and orange(), typed and not, beside the same loops over the finished list.
TEST(view_loops_match_stock) { world("visibility/viewloops", 0, nullptr, false); }
TEST(an_area_comes_in_a_view_with_the_first_of_its_turfs_listed) { world("visibility/area_place", 0, nullptr, false); }
// Things wider than a tile in the contents of the areas and turfs they reach over.
TEST(overhanging_contents_match_stock) { world("visibility/stock_overhang", 0, nullptr, false); }
TEST(infrared_sight_matches_stock) { world("visibility/stock_infrared", 0, nullptr, false); }
// Random boxes, steps and refusals, with every movement proc logged.
TEST(moves_match_stock_legacy) { world("movement/stock_moves_legacy", 0, nullptr, false); }
TEST(moves_match_stock_pixel) { world("movement/stock_moves_pixel", 0, nullptr, false); }
TEST(moves_match_stock_tile) { world("movement/stock_moves_tile", 0, nullptr, false); }
TEST(parity_file_is_a_file_value) { world("boot/boot_file_value"); }
TEST(parity_gradient_matches_stock) { world("boot/boot_gradient"); }
TEST(parity_type_icon_reads_as_the_file) { world("boot/boot_initial_icon"); }
TEST(parity_for_as_anything_visits_every_element) { world("boot/boot_for_as_anything", 0, nullptr, false); }
TEST(parity_step_runs_the_move_override) {
    world("boot/boot_step_move_override", 0, nullptr, false);
}  // the map is never freed
TEST(parity_unset_transform_reads_identity) { world("boot/boot_transform_read"); }
TEST(parity_icon_object_operators) { world("boot/boot_icon_arith"); }
TEST(parity_resource_values_carry_names) { world("boot/boot_resource_default"); }
TEST(parity_icon_file_operators) { world("boot/boot_resource_icon_arith"); }
// The same operation on a resource again: fresh resources, the same pixels (the operation memo).
TEST(parity_icon_op_repeat) { world("graphics/icon_op_repeat"); }
TEST(parity_vis_locs_edits) { world("visibility/vis_locs_edits", 0, nullptr, false); }
TEST(parity_vis_locs_order) { world("visibility/vis_locs_order", 0, nullptr, false); }
// del() takes the atom out of every vis_contents showing it; a replaced turf keeps what it holds and is shown by.
TEST(parity_vis_del_and_turf_replace) { world("visibility/vis_del", 0, nullptr, false); }
TEST(parity_vis_del_alias) { world("visibility/vis_del_alias", 0, nullptr, false); }
// vis_contents takes only atoms and images, and refuses an entry that would make a cycle, silently, one entry at a time.
TEST(parity_vis_contents_refuses_cycles) { world("visibility/vis_cycle", 0, nullptr, false); }
TEST(boot_verb_and_proc_may_share_a_name) { world("boot/boot_verb_and_proc_share_a_name"); }
TEST(boot_overlays_assignment_replaces_the_list) { world("boot/boot_overlays_assign"); }
TEST(boot_regex_underscore_methods) { world("boot/boot_regex_char"); }
TEST(boot_world_params_is_a_list) { world("boot/boot_world_params"); }

TEST(regex_mod_reads_both_operands_as_32_bit_integers) { world("regex/rx_mod"); }
TEST(regex_constructor_errors_and_size_limits_match_stock) { world("regex/rx_cons"); }
TEST(regex_quantifier_braces_and_nullable_operands_match_stock) {
    world("regex/rx_brace");
    world("regex/rx_count");
    world("regex/rx_bigcount");
}
TEST(regex_escapes_and_lookbehind_match_stock) {
    world("regex/rx_escapes");
    world("regex/rx_lookbehind");
}
TEST(regex_matching_semantics_match_stock) {
    world("regex/rx_semantics");
    world("regex/rx_wordb");
    world("regex/rx_wordb_walk");
    world("regex/rx_negclass");
    world("regex/rx_fold");
}
TEST(regex_find_replace_windows_match_stock) {
    world("regex/rx_window_a");
    world("regex/rx_window_b");
}
TEST(regex_text_builtins_with_a_regex_needle_match_stock) {
    world("regex/rx_textprocs");
    world("regex/rx_chars");
    world("regex/rx_split");
    world("regex/rx_split_flags");
}
// regex() as a proc (REGEX_QUOTE is regex(x, 1)), null and empty windows, line terminators under the m flag, empty
// matches in multi-byte text.
TEST(regex_proc_operations_windows_and_line_breaks_match_stock) {
    world("regex/rx_quote");
    world("regex/rx_windows");
    world("regex/rx_linebreak");
    world("regex/rx_linebreak2");
    world("regex/rx_empty");
}
TEST(regex_random_patterns_match_stock) {
    for (const char* w :
         {"regex/rx_fuzz1", "regex/rx_fuzz2", "regex/rx_fuzz3", "regex/rx_fuzz4", "regex/rx_fuzz5", "regex/rx_fuzz6"})
        world(w);
}
TEST(regex_pathological_patterns_finish_like_stock) { world("regex/rx_bound"); }
TEST(regex_search_is_bounded) { world("regex/rx_budget", 0, nullptr, true, ".within"); }
TEST(a_pointer_to_itself_ends_in_a_fault) { world("errors/pointer_to_itself", 0, nullptr, false, ".within"); }
TEST(boot_area_contents_add_moves_things_in) {
    world("boot/boot_area_contents", 0, nullptr, false);
    world("boot/boot_area_sweep", 0, nullptr, false);
}

// An area's cached contents view owns a reference to everything it lists. The count that del() trusts to stop
// its heap walk has to be right without it: moving or deleting something must not leave the view holding it,
// or every such del() walks the whole heap, and an object whose last holder lets go outlives it.
TEST(area_contents_view_does_not_hold_what_left) {
    world("contents/del_area_view", 0, nullptr, false);
    Run r = runWorld("contents/del_area_view");
    CHECK_EQ(r.tableWalks, 0u);
}

// walk and the step family: the repeating mover's phase, replacement and cancellation, the route around a wall,
// and every with-Speed overload leaving the operand stack balanced.
TEST(movement_walk_loops_match_stock) {
    world("movement/walk_loop", 0, nullptr, false);
    world("movement/walk_speed", 0, nullptr, false);
    world("movement/walk_move", 0, nullptr, false);
}

TEST(sleep_of_tick_lag_is_one_tick) { world("scheduling/sleep_tick_lag", 0, nullptr, false); }

// /icon on real .dmi sheets: read and edit pixels, the constructor forms, states, directions and frames, and the "bad
// icon operation" reports. `.appearance =` between atoms, images and mutable_appearances, and the compiled `text`
// default.
TEST(appearance_assignment_and_text_match_stock) { world("appearance/appearanceset", 0, nullptr, false); }
// What an atom shares and what it keeps of overlays/underlays/filters through `.appearance =` and the copies.
TEST(overlay_lists_through_appearance_match_stock) { world("appearance/overlayappear"); }
// Taking an appearance out of an overlays list by `-=`, Remove and RemoveAll matches what reads the same.
TEST(overlay_removal_by_appearance_matches_stock) { world("appearance/appearanceq"); }
// An entry added to overlays or underlays is a snapshot: changing the image, mutable_appearance or atom afterwards
// leaves it as it was.
TEST(overlay_entries_are_snapshots_like_stock) { world("appearance/overlaysnap"); }
// `for(x in world)` walks the live tables: an atom made inside the loop is visited, one deleted before its turn is not.
TEST(for_of_a_type_walks_datums_and_clients) { world("contents/itertype"); }
TEST(for_in_world_is_live_like_stock) { world("contents/iterlive", 0, nullptr, false); }  // its atoms stay in the world
// What assigning color, plane, alpha and the pixel offsets stores.
TEST(visual_var_assignment_matches_stock) { world("appearance/appearvals"); }
// Every appearance var of an obj, turf, image and mutable_appearance, given each kind of value.
TEST(visual_vars_store_what_stock_stores) { world("appearance/visualvars", 0, nullptr, false); }
// A type whose compiled plane, offset or colour is kept in another form: instances, initial(), subtypes, a saved file.
TEST(compiled_visual_values_match_stock) { world("appearance/typelooks", 0, nullptr, false); }
// What overlays holds after each kind of value is added, taken out, assigned or written by index.
TEST(overlay_entries_are_static_appearances) {
    const std::filesystem::path home = std::filesystem::current_path();
    std::filesystem::current_path(WITHIN_VM_DATA "/appearance");  // it reads looks.dmi as a file()
    world("appearance/looklist");
    std::filesystem::current_path(home);
}
// What reading, writing, comparing and deleting a static appearance does.
TEST(static_appearances_match_stock) { world("appearance/looks", 0, "BUG: "); }

TEST(filters_match_stock) {
    world("appearance/filterargs", 0, nullptr, false);
    world("appearance/mafilters", 0, nullptr, false);
    world("language/specialvalues", 0, nullptr, false);  // and generators, alists
}
// Built-ins given vectors, values of the wrong kind, quarter turns, styled text and files with odd bytes; and what a
// world record holds next to a client script and a hub password.
TEST(builtins_match_stock_at_their_edges) { world("language/stdlibedges", 0, "BUG: ", false); }
// Reading, writing and calling what a value of each kind does not have; how an error report names what it is about,
// and how it shortens after nineteen; and the world's own vars.
TEST(missing_members_match_stock) {
    world("errors/memberaccess", 0,
          "BUG: |/proc/r_pt_20 |/proc/r_vars_6 |/proc/r_vars_23 |/proc/w_len_12 |/proc/r_name_19 ", false);
}
TEST(error_reports_match_stock) {
    world("errors/errorwording", 0, "BUG: ", false);
    world("errors/errorreports", 0, "BUG: ", false);
}
// What number a \ref starts with, and that a freed datum's never finds a filter or a vector made since.
TEST(ref_kinds_match_stock) { world("errors/refkinds", 0, nullptr, false); }
TEST(world_vars_match_stock) {
    setenv("TZ", "XXX-1", 1);  // world.timezone in the expected file is one hour ahead of UTC
    tzset();
    world("world/worldvars", 0, nullptr, false);
    unsetenv("TZ");
    tzset();
}
TEST(vars_lists_match_stock) {
    world("types/varslist", 0, "BUG: ", false);
    world("types/varsread", 0, nullptr, false);
    world("types/varsops", 0, nullptr, false);
    world("types/varssaved", 0, nullptr, false);
}
TEST(pixlocs_match_stock) { world("movement/pixloc", 0, nullptr, false); }

TEST(icon_pixels_match_stock) {
    world("graphics/icon_meta", 0, nullptr, false);
    world("graphics/icon_ops", 0, nullptr, false);
    world("graphics/icon_blend", 0, nullptr, false);
    world("graphics/icon_geo", 0, nullptr, false);
    world("graphics/icon_flip", 0, "TU45|TU30", false);
    world("graphics/icon_procs", 0, "TURN45|TURN30", false);
    world("graphics/icon_arity", 0, nullptr, false);
    world("graphics/icon_globalres", 0, nullptr, false);
    world("graphics/icon_typedefaults", 0, nullptr, false);
    world("graphics/icon_multi", 0, nullptr, false);
    world("graphics/icon_edge", 0, "SCALE-FLOAT", false);  // a fractional size resamples one level off on some pixels
    world("graphics/icon_movement", 0, nullptr, false);    // repeated names, and movement states picked by `moving`
    // Blend grows the receiver to the larger direction and frame counts, and Insert with a direction takes that
    // direction of the source.
    world("graphics/icon_dirs", 0, nullptr, false);
    world("graphics/icon_reshape", 0, nullptr, false);  // Scale, Turn, Flip, SwapColor, GetPixel
    world("graphics/icon_empty", 0, nullptr, false);
}

// Runs a world in an empty folder and gives back that folder.
static std::filesystem::path worldInFolder(const char* name, const char* ignorePrefix = nullptr) {
    namespace fs = std::filesystem;
    const fs::path home = fs::current_path(),
                   dir = fs::temp_directory_path() / ("within_" + fs::path(name).filename().string());
    fs::create_directories(dir / "out");
    fs::current_path(dir);
    world(name, 0, ignorePrefix, false);
    fs::current_path(home);
    return dir;
}

TEST(gif_icons_and_icon_files_match_stock) { worldInFolder("graphics/icon_files", "file new|fcopy_rsc new"); }

TEST(icon_files_outside_the_world_folder_are_refused) {
    const std::string got = runWorld("graphics/icon_safety", 100000, vm::SecurityLevel::Safe).log;
    CHECK_EQ(firstDiff(slurp(std::string(WITHIN_VM_DATA) + "/graphics/icon_safety.expected"), got), std::string());
}

// Insert(), extraction and Blend(): the cells, and the text of the .dmi files written.
TEST(written_icons_match_stock) {
    namespace fs = std::filesystem;
    std::vector<fs::path> files;
    for (const auto& e : fs::directory_iterator(worldInFolder("graphics/icon_export") / "out"))
        files.push_back(e.path());
    std::sort(files.begin(), files.end());
    std::string got;
    for (const fs::path& p : files) {
        const std::string bytes = slurp(p.string());
        std::string text;
        vm::icon::description({reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size()}, text);
        got += "== " + p.filename().string() + "\n" + text;
    }
    const std::string d = firstDiff(slurp(std::string(WITHIN_VM_DATA) + "/graphics/icon_export.dmitext"), got);
    if (!d.empty()) std::printf("  icon_export.dmitext differs from stock at %s\n", d.c_str());
    CHECK(d.empty());
}

// image() runs New() of /image.
TEST(image_new_matches_stock) { world("graphics/image_new", 0, "Del", false); }

TEST(looks_inside_themselves_match_stock) { world("appearance/look_cycles", 0, nullptr, false); }

// What a filter read from a list is afterwards, and the numbers unnamed filters get.
TEST(filter_handles_match_stock) {
    world("appearance/filter_handles", 0, nullptr, false);
    world("appearance/filter_numbers", 0, nullptr, false);
}

TEST(animate_forms_match_stock) {
    world("graphics/animate_forms", 0, nullptr, false);
    world("graphics/animate_look", 0, nullptr, false);
}

// fcopy, text2file, fdel, flist on the disk, and an icon written with fcopy read back as pixels.
// flist() gives a directory in the file system's own order, so those lines are compared sorted.
std::string sortLists(const std::string& log) {
    std::istringstream is(log);
    std::string out, line;
    while (std::getline(is, line)) {
        size_t a = line.find(" ["), b = line.rfind(']');
        if ((line.rfind("FLIST", 0) == 0 || line.rfind("CLEAN", 0) == 0) && a != std::string::npos && b > a + 2) {
            std::istringstream items(line.substr(a + 2, b - a - 2));
            std::vector<std::string> v;
            for (std::string s; std::getline(items, s, ',');) v.push_back(s);
            std::sort(v.begin(), v.end());
            line.resize(a + 2);
            for (size_t i = 0; i < v.size(); i++) line += (i ? "," : "") + v[i];
            line += "]";
        }
        out += line + "\n";
    }
    return out;
}
TEST(file_operations_match_stock) {
    Run r = runWorld("files/file_ops");
    std::string want = slurp(std::string(WITHIN_VM_DATA) + "/files/file_ops.expected");
    std::string d = firstDiff(sortLists(want), sortLists(r.log), nullptr);
    if (!d.empty()) std::printf("  file_ops differs from stock at %s\n", d.c_str());
    CHECK(d.empty());
    CHECK_EQ(r.defects, uint64_t(0));
}

// length() of a file(), a resource and the rest, and fcopy_rsc() of a file().
TEST(file_length_matches_stock) { world("files/file_length", 0, nullptr, false); }

// What fcopy_rsc() made of a file, once the file is written to or gone.
TEST(copied_files_match_stock) { worldInFolder("files/file_copy"); }

// A resource literal handed to the file builtins.
TEST(file_builtins_on_a_resource_match_stock) { world("files/file_resource", 0, nullptr, false); }

TEST(generator_num_distributions_match_stock) { world("language/gen_num", 0, nullptr, false); }
TEST(boot_ui_builtins_with_no_player) { world("client/ui_no_player", 0, nullptr, false); }

TEST(ftp_run_win_match_stock) {
    world("client/ftp_run", 0, nullptr, false);
    std::remove("/tmp/within_ftp_probe.sav");  // the world names it by this path
    world("client/win_client", 0, nullptr, false);
}

// get_steps_to: the whole path, around a wall with one gap, through density for a non-dense mover, and a partial
// path when the target is sealed off. bound_pixloc and the pixloc var: the bounding box's points.
TEST(steps_and_pixloc_match_stock) {
    world("movement/steps_to", 0, nullptr, false);
    world("movement/bound_pixloc", 0, nullptr, false);
}

// A compiled desc reaches the instance, its vars and initial(), inherited and overridden, on every atom kind.
TEST(compiled_desc_matches_stock) { world("types/desc_default", 0, nullptr, false); }

// The compiled maptext and its box, suffix, gender and appearance_flags of a type reach instances, inherited and
// overridden, on narrow and wide worlds alike.
TEST(compiled_type_record_defaults_match_stock) {
    world("loader/typerec", 0, nullptr, false);
    world("loader/typerec_wide", 0, nullptr, false);
}

// world.Export against nothing that listens: every shape answers, with and without the network plugged in.
TEST(world_export_matches_stock) {
    world("world/world_export", 0, nullptr, false);
#ifdef WITHIN_HAVE_NETCLIENT
    auto net = netclient::makeEngine();
    gNet = net.get();
    world("world/world_export", 0, nullptr, false);
    gNet = nullptr;
#endif
}
TEST(world_export_yields_like_stock) {
    world("world/world_export_yield", 0, nullptr, false);
#ifdef WITHIN_HAVE_NETCLIENT
    auto net = netclient::makeEngine();
    gNet = net.get();
    world("world/world_export_yield", 0, nullptr, false);
    gNet = nullptr;
#endif
}
#ifdef WITHIN_HAVE_NETCLIENT
TEST(world_export_reaches_the_network_like_stock) {
    Loopback http(serveHttp), topic(serveTopic);
    CHECK(http.port() != 0 && topic.port() != 0);
    setenv("WITHIN_EXPORT_HTTP", std::to_string(http.port()).c_str(), 1);
    setenv("WITHIN_EXPORT_TOPIC", std::to_string(topic.port()).c_str(), 1);
    auto net = netclient::makeEngine();
    gNet = net.get();
    world("world/world_export_net", 0, nullptr, false);
    gNet = nullptr;
    unsetenv("WITHIN_EXPORT_HTTP");
    unsetenv("WITHIN_EXPORT_TOPIC");
}
TEST(netclient_parses_curl_header_dumps) {
    int status = 0;
    auto h = netclient::parseHeaderBlocks(
        "HTTP/1.1 302 Found\r\nLocation: /a\r\nX-B:  two \r\n\r\nHTTP/1.1 100 Continue\r\n\r\nHTTP/2 "
        "200\r\nContent-Type: text/plain\r\n\r\n",
        status);
    CHECK_EQ(status, 200);
    CHECK_EQ(h.size(), size_t(2));
    CHECK_EQ(h[0][1].second, std::string("two"));
    CHECK_EQ(netclient::bodyName("http://h/a/b.dat?q=1", 200, "text/plain; charset=utf-8"), std::string("b.txt"));
    CHECK_EQ(netclient::bodyName("http://h/a/b.dat", 200, ""), std::string("b.dat"));
    CHECK_EQ(netclient::bodyName("http://h/a/", 200, "text/plain"), std::string("body"));
    CHECK_EQ(netclient::bodyName("http://h/a", 404, "text/plain"), std::string("body"));
}
#endif

// get_step_rand against walls, dense mobs and the map's edge, compared by band since the draws are random.
TEST(get_step_rand_bands_match_stock) { world("movement/step_rand", 0, nullptr, false); }

// A savefile kept on disk: the first run writes, the second opens the same file and reads it back.
TEST(savefile_persists_across_runs) {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / "within_savefile_test";
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::path home = fs::current_path();
    fs::current_path(dir);
    fs::remove("within_savefile_probe.sav", ec);
    world("savefiles/savefile_disk", 0, nullptr, false);
    world("savefiles/savefile_disk", 0, nullptr, false, ".expected2");
    fs::current_path(home);
    fs::remove_all(dir, ec);
}

TEST(memlimit_spellings) {
    uint64_t b = 1;
    std::string err;
    CHECK(vm::parseMemLimit("off", b, err));
    CHECK_EQ(b, uint64_t(0));
    CHECK(vm::parseMemLimit("8GiB", b, err));
    CHECK_EQ(b, uint64_t(8) << 30);
    CHECK(vm::parseMemLimit("512MiB", b, err));
    CHECK_EQ(b, uint64_t(512) << 20);
    CHECK(vm::parseMemLimit("2G", b, err));
    CHECK_EQ(b, uint64_t(2) << 30);
    CHECK(vm::parseMemLimit("1048576", b, err));
    CHECK_EQ(b, uint64_t(1) << 20);
    CHECK(vm::parseMemLimit("auto", b, err));
    CHECK_EQ(b, vm::memTotalBytes() / 10 * 7);
    CHECK(vm::parseMemLimit("50%", b, err));
    CHECK(b > 0 && b <= vm::memTotalBytes());
    CHECK(!vm::parseMemLimit("lots", b, err));
    CHECK(!vm::parseMemLimit("12 parsecs", b, err));
}

// -memlog's owner line: the counter-only form and the full walk both name every owner.
TEST(memlog_owner_line_names_every_owner) {
    std::string err;
    auto d = dmb::Dmb::load(std::string(WITHIN_VM_DATA) + "/errors/mem_pending_lists.dmb", &err);
    CHECK(d != nullptr);
    if (!d) return;
    Heap heap;
    vm::Program prog(heap, *d);
    vm::Interp in(prog);
    in.boot(100000);
    std::string cheap = vm::memoryOwnerLine(in, false), full = vm::memoryOwnerLine(in, true);
    for (const char* f : {"owners rss=", " malloc=", " datums=", " turfs=", " lists=", " strings=", " id_tables=",
                          " icon_caches=", "derived icons"}) {
        CHECK(cheap.find(f) != std::string::npos);
        CHECK(full.find(f) != std::string::npos);
    }
    CHECK(cheap.find(" types[") == std::string::npos);
    CHECK(full.find(" types[") != std::string::npos);
    CHECK(cheap.find('\n') == std::string::npos && full.find('\n') == std::string::npos);
    // Cost: the counter form is O(1); the walk is what the cap does.
    auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; ++i) (void)vm::memoryOwnerLine(in, false);
    auto t1 = std::chrono::steady_clock::now();
    (void)vm::memoryOwnerLine(in, true);
    auto t2 = std::chrono::steady_clock::now();
    std::printf("  owner line: counters %.1f us, full walk %.1f us\n",
                std::chrono::duration<double, std::micro>(t1 - t0).count() / 100,
                std::chrono::duration<double, std::micro>(t2 - t1).count());
    std::printf("  %s\n  %s\n", cheap.c_str(), full.c_str());
}

// A world that grows forever and never sleeps is stopped by the cap: exit status 70, the DM stack and the owners.
TEST(memory_cap_stops_a_leak_and_says_what_holds_it) {
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / ("within_memcap_test_" + std::to_string(getpid()));
    std::error_code ec;
    fs::create_directories(dir, ec);
    fs::copy_file(std::string(WITHIN_VM_DATA) + "/errors/memcap_leak.dmb", dir / "memcap_leak.dmb",
                  fs::copy_options::overwrite_existing, ec);
    std::string cmd = "cd '" + dir.string() + "' && '" + WITHIN_VMRUN + "' -memlimit 256MiB memcap_leak.dmb 2>&1";
    std::string out;
    int status = -1;
    if (FILE* p = popen(cmd.c_str(), "r")) {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
        status = pclose(p);
    }
    fs::remove_all(dir, ec);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 70);
    CHECK(out.find("MEMORY CAP EXCEEDED") != std::string::npos);
    CHECK(out.find("proc name: grow (/proc/grow)") != std::string::npos);
    CHECK(out.find("top memory owners") != std::string::npos);
    CHECK(out.find("/datum/row") != std::string::npos);
}

namespace {

void writeFile(const std::filesystem::path& p, const std::string& text) { std::ofstream(p, std::ios::binary) << text; }

std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
    return s;
}

std::string foldInstall(std::string s) {
    for (size_t at = 0; (at = s.find("libbyond.so", at)) != std::string::npos;) {
        size_t b = at;
        while (b > 0 && s[b - 1] != ' ' && s[b - 1] != '\'' && s[b - 1] != '\n') --b;
        s.replace(b, at + 11 - b, "<install>/libbyond.so");
        at = b + 21;
    }
    return s;
}

void securityWorld(const char* name, const char* level, vm::SecurityLevel sec) {
    namespace fs = std::filesystem;
    std::string data = WITHIN_VM_DATA;
    fs::path root = fs::temp_directory_path() / ("within_sec_" + std::to_string(getpid()));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "ws" / "sub", ec);
    fs::create_directories(root / "wsx", ec);
    fs::create_directories(root / "out", ec);
    writeFile(root / "ws" / "rel.txt", "a\n");
    writeFile(root / "ws" / "sub" / "in.txt", "b\n");
    writeFile(root / "ws" / "seed.txt", "seed\n");
    writeFile(root / "ws" / "del.txt", "d\n");
    writeFile(root / "wsx" / "e.txt", "e\n");
    writeFile(root / "outside.txt", "o\n");
    writeFile(root / "out" / "x.txt", "x\n");
    fs::copy_file(data + "/security/a1.dmi", root / "ws" / "ic.dmi", ec);
    fs::create_directory_symlink(root / "out", root / "ws" / "link", ec);
    fs::create_symlink(root / "out" / "x.txt", root / "ws" / "fsym.txt", ec);
    fs::path home = fs::current_path();
    fs::current_path(root / "ws");
    Run r = runWorld(name, 100000, sec);
    fs::current_path(home);
    fs::remove_all(root, ec);
    // The fixture's path and the library path are the only text that differs between machines.
    std::string got = replaceAll(r.log, (root / "ws").string(), "W");
    got = foldInstall(got);
    std::string label = std::string(name) + " at -" + level;
    std::string want = slurp(data + "/" + name + "." + level + ".expected");
    std::string d = firstDiff(want, got);
    if (!d.empty()) {
        std::printf("  %s differs from stock at %s\n", label.c_str(), d.c_str());
        ++wt::failures();
    }
    for (const auto& m : r.defectMsgs) std::printf("  %s: vm defect: %s\n", label.c_str(), m.c_str());
    CHECK_EQ(r.defects, uint64_t(0));
}

}  // namespace

TEST(security_levels_match_stock) {
    struct L {
        const char* name;
        vm::SecurityLevel sec;
    };
    const L levels[] = {{"ultrasafe", vm::SecurityLevel::Ultrasafe},
                        {"safe", vm::SecurityLevel::Safe},
                        {"trusted", vm::SecurityLevel::Trusted}};
    for (const char* w :
         {"security/sec_paths", "security/sec_writes", "security/sec_ops", "security/sec_exec", "security/sec_fileout"})
        for (const L& l : levels) securityWorld(w, l.name, l.sec);
}

TEST(a_world_with_no_flag_is_ultrasafe) {
    vm::SecurityLevel l = vm::SecurityLevel::Trusted;
    CHECK(vm::parseSecurityFlag("-safe", l) && l == vm::SecurityLevel::Safe);
    CHECK(vm::parseSecurityFlag("-ultrasafe", l) && l == vm::SecurityLevel::Ultrasafe);
    CHECK(vm::parseSecurityFlag("-trusted", l) && l == vm::SecurityLevel::Trusted);
    CHECK(!vm::parseSecurityFlag("-secure", l));
    Heap heap;
    auto d = dmb::Dmb::load(std::string(WITHIN_VM_DATA) + "/security/sec_paths.dmb", nullptr);
    CHECK(d != nullptr);
    if (!d) return;
    vm::Program prog(heap, *d);
    vm::Interp in(prog);
    CHECK(in.security == vm::SecurityLevel::Ultrasafe);
}

TEST(call_ext_matches_stock) {
    namespace fs = std::filesystem;
    if (std::system("cc --version >/dev/null 2>&1") != 0) {
        std::printf("  call_ext_matches_stock: no C compiler, skipped\n");
        return;
    }
    fs::path dir = fs::temp_directory_path() / ("within_callext_test_" + std::to_string(getpid()));
    std::error_code ec;
    fs::create_directories(dir / "home" / ".byond" / "bin", ec);
    std::string data = WITHIN_VM_DATA "/files";
    fs::copy_file(data + "/callext.dmb", dir / "callext.dmb", fs::copy_options::overwrite_existing, ec);
    auto build = [&](const std::string& who, const fs::path& out) {
        std::string cc =
            "cc -shared -fPIC -DWHO='\"" + who + "\"' -o '" + out.string() + "' '" + data + "/callext_lib.c'";
        return std::system(cc.c_str()) == 0;
    };
    bool ok = build("CWD", dir / "tiny.so") && build("CWD", dir / "both.so") &&
              build("HOME", dir / "home" / ".byond" / "bin" / "both.so") &&
              build("HOME", dir / "home" / ".byond" / "bin" / "homeonly.so");
    CHECK(ok);
    std::string cmd = "cd '" + dir.string() + "' && HOME='" + (dir / "home").string() + "' '" + WITHIN_VMRUN +
                      "' -trusted -boot callext.dmb 2>&1";
    std::string out;
    if (FILE* p = popen(cmd.c_str(), "r")) {
        char buf[4096];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
        pclose(p);
    }
    fs::remove_all(dir, ec);
    std::string d = firstDiff(foldInstall(slurp(data + "/callext.expected")), foldInstall(out), nullptr);
    if (!d.empty()) std::printf("  callext differs from stock at %s\n", d.c_str());
    CHECK(d.empty());
}

// ---- the proc-execution boundary --------------------------------------------------------------------
// The handler behind abs() is swapped for one that fails the way the engine can: a C++ exception, or a fatal
// signal. Each failure must end victim() with a runtime error, resume its caller with null, and leave the world
// running, twice over.
namespace guardtest {

constexpr uint16_t kAbs = 0x68;

vm::Status throwsError(vm::Interp&, vm::Frame&, const vm::Ins&) { throw std::runtime_error("boom"); }
vm::Status throwsBadAlloc(vm::Interp&, vm::Frame&, const vm::Ins&) { throw std::bad_alloc(); }
vm::Status throwsNonStd(vm::Interp&, vm::Frame&, const vm::Ins&) { throw 7; }
vm::Status storesToNull(vm::Interp&, vm::Frame&, const vm::Ins&) {
    volatile int* p = nullptr;
    *p = 1;
    return vm::Status::Ok;
}
vm::Status dividesByZero(vm::Interp&, vm::Frame&, const vm::Ins&) {
#if defined(__x86_64__)
    asm volatile("xor %%ecx, %%ecx; mov $1, %%eax; cltd; idiv %%ecx" ::: "eax", "edx", "ecx", "cc");
#else
    std::raise(SIGFPE);
#endif
    return vm::Status::Ok;
}
vm::Status aborts(vm::Interp&, vm::Frame&, const vm::Ins&) { std::abort(); }
volatile int gDepthLimit = 1 << 30;
__attribute__((noinline)) int descend(int n) {
    volatile char pad[2048];
    pad[0] = char(n);
    return n >= gDepthLimit ? 0 : descend(n + 1) + pad[0];
}
vm::Status overflowsStack(vm::Interp&, vm::Frame&, const vm::Ins&) {
    return descend(0) ? vm::Status::Ok : vm::Status::Ok;
}

size_t count(const std::string& hay, const std::string& needle) {
    size_t n = 0;
    for (size_t at = hay.find(needle); at != std::string::npos; at = hay.find(needle, at + 1)) ++n;
    return n;
}

void run(const char* what, vm::OpFn fn, const char* message, bool signalKind) {
    if (signalKind && !vm::guard::enabled()) {
        std::printf("  %s: signal guard is off in this build, skipped\n", what);
        return;
    }
    vm::OpFn old = vm::Interp::swapOp(kAbs, fn);
    std::string path = std::string(WITHIN_VM_DATA) + "/errors/noabort_guard.dmb", err;
    auto d = dmb::Dmb::load(path, &err);
    CHECK(d != nullptr);
    if (!d) {
        vm::Interp::swapOp(kAbs, old);
        return;
    }
    std::string log;
    uint64_t faults = 0;
    Heap heap;
    {
        vm::Program prog(heap, *d);
        vm::Interp in(prog);
        in.logSink = [&](std::string_view s) {
            log.append(s);
            log += '\n';
        };
        in.boot(100000);
        faults = in.internalFaults;
    }
    vm::Interp::swapOp(kAbs, old);
    bool ok = count(log, "start\n") == 1 && count(log, "end\n") == 1 && count(log, "victim not reached") == 0 &&
              count(log, "outer resumed with null") == 2 &&
              count(log, std::string("runtime error: vm defect: ") + message) == 2 &&
              count(log, "proc name: victim (/proc/victim)") == 2 && faults == 2;
    if (!ok)
        std::printf("  %s: unexpected log (internalFaults=%llu)\n%s\n", what, (unsigned long long)faults, log.c_str());
    CHECK(ok);
}

}  // namespace guardtest

TEST(boundary_turns_a_cpp_exception_into_a_runtime_error) {
    guardtest::run("runtime_error", guardtest::throwsError, "internal error: boom", false);
    guardtest::run("bad_alloc", guardtest::throwsBadAlloc, "internal error: std::bad_alloc", false);
    guardtest::run("non-std exception", guardtest::throwsNonStd, "internal error: unknown exception", false);
}

TEST(boundary_turns_a_fatal_signal_into_a_runtime_error) {
    vm::guard::optIn();
    guardtest::run("null store", guardtest::storesToNull, "internal fault: SIGSEGV", true);
    guardtest::run("divide by zero", guardtest::dividesByZero, "internal fault: SIGFPE", true);
    guardtest::run("abort", guardtest::aborts, "internal fault: SIGABRT", true);
    guardtest::run("stack overflow", guardtest::overflowsStack, "internal fault: SIGSEGV", true);
}

// Each of these killed the process before: x % -1 on the 64-bit minimum (SIGFPE), splicetext bounds outside the
// text (an uncaught std::out_of_range), a long text through the regex matcher (stack overflow).
TEST(noabort_arith_and_text_edges_match_stock) { world("errors/noabort_arith", 0, nullptr, false); }
TEST(noabort_regex_over_a_long_text_matches_stock) { world("errors/noabort_regex", 0, nullptr, false); }
TEST(noabort_refused_allocations_match_stock) {
    world("errors/noabort_oom", 0, nullptr, false);
    world("errors/noabort_ids", 0, nullptr, false);
}

TEST_MAIN
