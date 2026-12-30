#include "netclient.h"

#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cerrno>
#include <fcntl.h>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <thread>

namespace within::netclient {

namespace {

using Clock = std::chrono::steady_clock;

constexpr int kHttpTimeoutSec = 600;
constexpr int kTopicTimeoutMs = 200000;
constexpr int kConnectTimeoutMs = 10000;

std::string cfgQuote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o.push_back('\\');
        o.push_back(c);
    }
    o.push_back('"');
    return o;
}

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t')) ++a;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) --b;
    return s.substr(a, b - a);
}

struct Req {
    bool topic = false;
    // http
    pid_t pid = -1;
    std::string dir, url;
    Clock::time_point deadline;
    // topic
    std::thread th;
    std::atomic<bool> done{false}, stop{false};
    vm::NetReply topicReply;
    // a request that failed before anything started
    bool preFailed = false;
};

// ---- topic ----

bool waitFd(int fd, short ev, int ms, const std::atomic<bool>& stop) {
    auto end = Clock::now() + std::chrono::milliseconds(ms);
    while (!stop) {
        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(end - Clock::now()).count();
        if (left <= 0) return false;
        pollfd p{fd, ev, 0};
        int r = ::poll(&p, 1, int(std::min<long>(left, 100)));
        if (r > 0) return true;
        if (r < 0 && errno != EINTR) return false;
    }
    return false;
}

int connectTo(const std::string& host, uint16_t port, const std::atomic<bool>& stop) {
    addrinfo hints{}, *res = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0) return -1;
    int fd = -1;
    for (addrinfo* a = res; a && fd < 0 && !stop; a = a->ai_next) {
        int s = ::socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (s < 0) continue;
        int fl = fcntl(s, F_GETFL, 0);
        fcntl(s, F_SETFL, fl | O_NONBLOCK);
        int rc = ::connect(s, a->ai_addr, a->ai_addrlen);
        bool ok = rc == 0;
        if (!ok && errno == EINPROGRESS && waitFd(s, POLLOUT, kConnectTimeoutMs, stop)) {
            int err = 0;
            socklen_t len = sizeof err;
            ok = getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0;
        }
        if (ok) {
            fcntl(s, F_SETFL, fl);
            fd = s;
        } else {
            ::close(s);
        }
    }
    freeaddrinfo(res);
    return fd;
}

// The classic topic exchange: one frame out, one frame back. A frame is [0x00 0x83][length BE][body]; the topic
// body is five zero bytes, the text and a NUL, the answer's body a type byte (0 none, 6 text with its NUL, 0x2a a
// little-endian float) and the value.
vm::NetReply runTopic(const vm::NetRequest& rq, const std::atomic<bool>& stop) {
    vm::NetReply out;
    out.kind = vm::NetReply::TopicNull;
    if (rq.port == 0 || rq.host.empty() || rq.query.size() > 60000) return out;
    int fd = connectTo(rq.host, rq.port, stop);
    if (fd < 0) return out;
    std::string body(5, '\0');
    body += rq.query;
    body.push_back('\0');
    std::string frame("\x00\x83", 2);
    frame.push_back(char(body.size() >> 8));
    frame.push_back(char(body.size() & 255));
    frame += body;
    size_t off = 0;
    while (off < frame.size()) {
        ssize_t n = ::send(fd, frame.data() + off, frame.size() - off, MSG_NOSIGNAL);
        if (n <= 0) {
            ::close(fd);
            return out;
        }
        off += size_t(n);
    }
    std::string in;
    auto want = [&](size_t n) {
        while (in.size() < n) {
            if (!waitFd(fd, POLLIN, kTopicTimeoutMs, stop)) return false;
            char buf[4096];
            ssize_t r = ::recv(fd, buf, sizeof buf, 0);
            if (r <= 0) return false;
            in.append(buf, size_t(r));
        }
        return true;
    };
    if (want(4) && uint8_t(in[0]) == 0 && uint8_t(in[1]) == 0x83) {
        size_t len = (size_t(uint8_t(in[2])) << 8) | uint8_t(in[3]);
        if (want(4 + len) && len >= 1) {
            uint8_t type = uint8_t(in[4]);
            if (type == 0x06) {
                size_t end = in.find('\0', 5);
                out.kind = vm::NetReply::TopicText;
                out.text = in.substr(5, (end == std::string::npos || end > 4 + len ? 4 + len : end) - 5);
            } else if (type == 0x2a && len >= 5) {
                float f;
                std::memcpy(&f, in.data() + 5, 4);
                out.kind = vm::NetReply::TopicNum;
                out.num = f;
            }
        }
    }
    ::close(fd);
    return out;
}

}  // namespace

std::vector<std::vector<std::pair<std::string, std::string>>> parseHeaderBlocks(const std::string& dump, int& status) {
    std::vector<std::vector<std::pair<std::string, std::string>>> hops;
    status = 0;
    std::istringstream in(dump);
    std::string line;
    bool open = false, skip = false;
    while (std::getline(in, line)) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) {
            open = false;
            continue;
        }
        if (!open) {  // a status line starts a block
            open = true;
            size_t sp = line.find(' ');
            int code = sp == std::string::npos ? 0 : std::atoi(line.c_str() + sp + 1);
            skip = code >= 100 && code < 200;
            if (!skip) {
                status = code;
                hops.emplace_back();
            }
            continue;
        }
        size_t c = line.find(':');
        if (skip || c == std::string::npos || line[0] == ' ' || line[0] == '\t') continue;
        hops.back().emplace_back(line.substr(0, c), trim(line.substr(c + 1)));
    }
    return hops;
}

// The leaf of the address, its extension replaced by the one the content type names; a body that did not come with
// a 200 is not given a name of its own.
std::string bodyName(const std::string& url, int status, const std::string& contentType) {
    if (status != 200) return "body";
    size_t b = url.find("://");
    std::string rest = b == std::string::npos ? url : url.substr(b + 3);
    size_t cut = rest.find_first_of("?#");
    if (cut != std::string::npos) rest.resize(cut);
    size_t slash = rest.find('/');
    std::string leaf = slash == std::string::npos ? std::string() : rest.substr(rest.rfind('/') + 1);
    if (leaf.empty() || leaf == "." || leaf == ".." || leaf.size() > 100 || leaf.find('\0') != std::string::npos)
        return "body";
    std::string ct = lower(contentType.substr(0, contentType.find(';')));
    ct = trim(ct);
    const char* ext = nullptr;
    if (ct == "text/html")
        ext = ".html";
    else if (ct == "text/css")
        ext = ".css";
    else if (ct == "text/plain" || ct == "text/xml")
        ext = ".txt";
    else if (ct == "application/json")
        ext = ".json";
    else if (ct == "application/javascript")
        ext = ".js";
    else if (ct == "image/png")
        ext = ".png";
    if (ext) {
        size_t dot = leaf.rfind('.');
        if (dot != std::string::npos && dot > 0) leaf.resize(dot);
        return leaf + ext;
    }
    if (!ct.empty()) {  // a type with no extension of its own files under the bare name
        size_t dot = leaf.rfind('.');
        if (dot != std::string::npos && dot > 0) leaf.resize(dot);
    }
    return leaf;
}

namespace {

class Engine final : public vm::NetEngine {
public:
    ~Engine() override {
        for (auto& kv : reqs_) kill(*kv.second);
        reqs_.clear();
        if (!root_.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(root_, ec);
        }
    }

    uint32_t start(const vm::NetRequest& rq) override {
        uint32_t id = next_++;
        auto r = std::make_unique<Req>();
        r->topic = rq.topic;
        if (rq.topic) {
            r->th = std::thread([p = r.get(), rq] {
                p->topicReply = runTopic(rq, p->stop);
                p->done = true;
            });
        } else if (!startCurl(*r, rq.url, id)) {
            r->preFailed = true;
        }
        reqs_[id] = std::move(r);
        return id;
    }

    bool poll(uint32_t id, vm::NetReply& out) override {
        auto it = reqs_.find(id);
        if (it == reqs_.end()) {
            out.kind = vm::NetReply::Failed;
            return true;
        }
        Req& r = *it->second;
        if (r.topic) {
            if (!r.done) return false;
            r.th.join();
            out = r.topicReply;
        } else if (r.preFailed) {
            out.kind = vm::NetReply::Failed;
        } else {
            int st = 0;
            pid_t w = waitpid(r.pid, &st, WNOHANG);
            if (w == 0) {
                if (Clock::now() < r.deadline) return false;
                ::kill(r.pid, SIGKILL);
                waitpid(r.pid, &st, 0);
                st = 1 << 8;
            }
            r.pid = -1;
            finishHttp(r, WIFEXITED(st) && WEXITSTATUS(st) == 0, out);
        }
        reqs_.erase(it);
        return true;
    }

    void cancel(uint32_t id) override {
        auto it = reqs_.find(id);
        if (it == reqs_.end()) return;
        kill(*it->second);
        reqs_.erase(it);
    }

private:
    std::map<uint32_t, std::unique_ptr<Req>> reqs_;
    uint32_t next_ = 1;
    std::string root_;
    std::map<std::string, std::string> bodies_;  // content -> the file it is kept in

    static void kill(Req& r) {
        if (r.topic) {
            r.stop = true;
            if (r.th.joinable()) r.th.join();
        } else if (r.pid > 0) {
            ::kill(r.pid, SIGKILL);
            int st;
            waitpid(r.pid, &st, 0);
            r.pid = -1;
        }
    }

    bool ensureRoot() {
        if (!root_.empty()) return true;
        const char* t = std::getenv("TMPDIR");
        std::string tpl = std::string(t && *t ? t : "/tmp") + "/within-export-XXXXXX";
        std::vector<char> buf(tpl.begin(), tpl.end());
        buf.push_back('\0');
        if (!mkdtemp(buf.data())) return false;
        root_ = buf.data();
        return true;
    }

    bool startCurl(Req& r, const std::string& url, uint32_t id) {
        for (unsigned char c : url)
            if (c <= 0x20 || c == 0x7f) return false;
        if (!ensureRoot()) return false;
        r.dir = root_ + "/" + std::to_string(id);
        r.url = url;
        std::error_code ec;
        std::filesystem::create_directory(r.dir, ec);
        if (ec) return false;
        int in[2];
        if (pipe(in) != 0) return false;
        signal(SIGPIPE, SIG_IGN);
        std::string hdr = r.dir + "/headers", body = r.dir + "/body";
        // Everything the child needs is built here: between fork and exec it may not allocate.
        const std::string timeout = std::to_string(kHttpTimeoutSec);
        pid_t pid = fork();
        if (pid < 0) {
            close(in[0]);
            close(in[1]);
            return false;
        }
        if (pid == 0) {
            dup2(in[0], 0);
            close(in[0]);
            close(in[1]);
            int nul = open("/dev/null", O_WRONLY);
            if (nul >= 0) {
                dup2(nul, 1);
                dup2(nul, 2);
            }
            // The server's sockets (the listen port, players' connections) must not outlive it in curl.
            close_range(3, ~0U, 0);
            // The address is a quoted config value, so nothing in it can add an option; only http and https are
            // followed, and no proxy or .curlrc is consulted.
            execlp("curl", "curl", "-q", "-sS", "--http1.1", "-m", timeout.c_str(), "-L", "--max-redirs", "30",
                   "--noproxy", "*", "--proto", "=http,https", "--proto-redir", "=http,https", "--max-filesize",
                   "67108864", "-A", "libbyond/516.1684", "-D", hdr.c_str(), "-o", body.c_str(), "-K", "-",
                   (char*)nullptr);
            _exit(127);
        }
        close(in[0]);
        std::string cfg = "url = " + cfgQuote(url) + "\n";
        size_t off = 0;
        while (off < cfg.size()) {
            ssize_t n = write(in[1], cfg.data() + off, cfg.size() - off);
            if (n <= 0) break;
            off += size_t(n);
        }
        close(in[1]);
        r.pid = pid;
        r.deadline = Clock::now() + std::chrono::seconds(kHttpTimeoutSec + 5);
        return true;
    }

    static std::string slurp(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        std::ostringstream o;
        o << f.rdbuf();
        return o.str();
    }

    // A body that equals one fetched before is the same file, under the name it first had.
    void finishHttp(Req& r, bool ok, vm::NetReply& out) {
        out.kind = vm::NetReply::Failed;
        if (!ok) return;
        int status = 0;
        auto hops = parseHeaderBlocks(slurp(r.dir + "/headers"), status);
        if (hops.empty() || status == 0) return;
        out.kind = vm::NetReply::Http;
        out.status = status;
        std::string ct;
        for (const auto& kv : hops.back())
            if (lower(kv.first) == "content-type") ct = kv.second;
        out.hops = std::move(hops);
        std::error_code ec;
        std::string body = r.dir + "/body";
        if (std::filesystem::exists(body, ec) && std::filesystem::file_size(body, ec) > 0) {
            std::string data = slurp(body);
            std::string& known = bodies_[data];
            if (known.empty()) {
                std::string named = r.dir + "/" + bodyName(r.url, status, ct);
                std::filesystem::rename(body, named, ec);
                known = ec ? body : named;
            }
            out.bodyPath = known;
        }
    }
};

}  // namespace

std::unique_ptr<vm::NetEngine> makeEngine() { return std::make_unique<Engine>(); }

}  // namespace within::netclient
