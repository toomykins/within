// The client-UI surface the world drives: text and link output, browse and browse_rsc, output to a control,
// winset/winclone/winshow, winexists, and the three questions a client answers (winget, alert, input). The
// interpreter reaches this through vm::Host; each call resolves the players it names and puts the frame on
// their wire in the order the world raised it. A frame for a client whose world-init burst is still being
// delivered waits and goes out when the session goes live.
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits.h>
#include <sstream>

#include "clienttext.h"
#include "game.h"
#include "net/resid.h"
#include "proto/resource_msgs.h"
#include "vm/ops.h"

namespace within::game {

using Clock = std::chrono::steady_clock;

namespace {

constexpr uint16_t kTypeLink = 0x0079, kTypeBrowse = 0x0084, kTypeWinset = 0x00a8, kTypeWinget = 0x00a9,
                   kTypeOutput = 0x00a7, kTypeWinclone = 0x00b1, kTypeWinshow = 0x00b2, kTypeAlert = 0x0092,
                   kTypeMeasureText = 0x00fc, kTypeInput = 0x0062, kTypeBrowseRsc = 0x00fe, kTypeResourceData = 0x009f,
                   kTypeVerbExpansion = 0x003f, kTypeResolveReply = 0x0039;
constexpr uint32_t kNullRef = 0xffff0000u;
constexpr uint8_t kInputFilterList = 0x40;
constexpr size_t kMaxDiskFile = 8u << 20;  // a larger file is pushed from the disk, not from memory
constexpr size_t kMaxDiskTotal = 64u << 20;

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// Percent-encoding with lower-case hex; letters, digits and -_.~ stay as they are.
std::string urlEncode(const std::string& in) {
    static const char* hex = "0123456789abcdef";
    std::string o;
    for (unsigned char c : in) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            o += static_cast<char>(c);
        } else {
            o += '%';
            o += hex[c >> 4];
            o += hex[c & 15];
        }
    }
    return o;
}

// The window id a browse() options string names, or "" when it names none. Delimiters are ';' and '&', and a
// ',' only when a key=value pair follows it.
std::string browseWindowName(const std::string& opts) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : opts) {
        if (c == ';' || c == '&') {
            parts.push_back(cur);
            cur.clear();
        } else {
            cur += c;
        }
    }
    parts.push_back(cur);
    auto trim = [](std::string s) {
        size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
        return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
    };
    for (std::string part : parts) {
        while (!part.empty()) {
            std::string seg = part;
            size_t c = part.find(',');
            if (c != std::string::npos && part.find('=', c + 1) != std::string::npos) {
                seg = part.substr(0, c);
                part = part.substr(c + 1);
            } else {
                part.clear();
            }
            size_t eq = seg.find('=');
            if (eq != std::string::npos && lower(trim(seg.substr(0, eq))) == "window") return trim(seg.substr(eq + 1));
        }
    }
    return "";
}

// A path inside the world directory, or "" when it would leave it.
std::string contained(const std::string& name) {
    std::string p = name;
    std::replace(p.begin(), p.end(), '\\', '/');
    if (p.empty() || p[0] == '/') return "";
    char root[PATH_MAX], full[PATH_MAX];
    if (!realpath(".", root)) return "";
    if (!realpath(p.c_str(), full)) return "";
    size_t n = std::strlen(root);
    if (std::strncmp(full, root, n) != 0 || (full[n] != '/' && full[n] != 0)) return "";
    struct stat st;
    if (stat(full, &st) != 0 || S_ISDIR(st.st_mode)) return "";
    return full;
}

bool readAll(const std::string& path, Bytes& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string s = ss.str();
    out.assign(s.begin(), s.end());
    return true;
}

uint8_t kindForName(const std::string& p) {
    size_t d = p.find_last_of('.');
    std::string e = d == std::string::npos ? "" : lower(p.substr(d));
    if (e == ".dmi") return dmb::kKindIcon;
    if (e == ".png") return dmb::kKindPng;
    if (e == ".gif") return dmb::kKindGif;
    if (e == ".ttf" || e == ".otf") return dmb::kKindTtf;
    if (e == ".ogg" || e == ".wav") return dmb::kKindSound;
    if (e == ".mid" || e == ".midi" || e == ".s3m" || e == ".mod" || e == ".it" || e == ".xm") return dmb::kKindMusic;
    return dmb::kKindFile;
}

}  // namespace

// ---- who a message reaches --------------------------------------------------------------------------------

// The session a client or a mob belongs to. A client is found by identity; a mob by the client it holds; and
// either by its ckey, which is all there is while /client/New is still running and the session has no link yet.
Session* Game::sessionFor(const Value& v) {
    if (!v.isHeap() || v.isString() || v.isList()) return nullptr;
    Tag t = v.tag();
    if (t != Tag::Client && t != Tag::Mob) return nullptr;
    // A mob belongs to the player whose client holds it now: one the client has left reaches nobody.
    Value c = t == Tag::Client ? v : varOf(v, "client");
    if (!c.isHeap()) return nullptr;
    for (auto& kv : sessions_) {
        Session& s = *kv.second;
        if (s.phase != Session::Phase::Closed && c.identical(s.client)) return &s;
    }
    // While /client/New runs the session has no link to the client yet: its key is all there is.
    Value ck = varOf(c, "ckey");
    if (ck.isString() && !ck.str()->view().empty()) {
        for (auto& kv : sessions_) {
            Session& s = *kv.second;
            if (s.admitted() && !s.client.isHeap() && vm::ckeyOf(s.ckey) == ck.str()->view()) return &s;
        }
    }
    return nullptr;
}

// Everyone `recv << x` delivers to: `world` is every player, a list the player of each element once, and a
// client or a mob its own.
std::vector<Session*> Game::sessionsFor(const Value& recv) {
    std::vector<Session*> out;
    if (recv.tag() == Tag::World) {
        if (recv.immediateId() != 0) return out;  // world.log
        for (auto& kv : sessions_)
            if (kv.second->admitted()) out.push_back(kv.second.get());
        return out;
    }
    if (recv.isList()) {
        for (const Value& e : *recv.list()) {
            Session* s = sessionFor(e);
            if (s && std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
        }
        return out;
    }
    if (Session* s = sessionFor(recv)) out.push_back(s);
    return out;
}

void Game::sendUi(Session& s, uint16_t type, const Bytes& body) {
    if (s.phase == Session::Phase::Closed || s.ended) return;
    if (s.phase != Session::Phase::Live) {
        s.early.push_back({type, body});
        return;
    }
    sendFrame(s, type, body);
}

void Game::flushEarly(Session& s) {
    std::vector<OutFrame> q;
    q.swap(s.early);
    for (auto& f : q) sendFrame(s, f.type, f.body);
}

// ---- text, link, browse -----------------------------------------------------------------------------------

void Game::output(const Value& recv, const std::string& text) {
    Bytes body = proto::encodeText({text});
    for (Session* s : sessionsFor(recv)) {
        if (cfg_.logText) log("text to " + s->ckey + ": " + text.substr(0, 300));
        sendUi(*s, ft::Text, body);
    }
}

void Game::link(const Value& recv, const std::string& url) {
    Bytes body = proto::encodeLink({url});
    for (Session* s : sessionsFor(recv)) sendUi(*s, kTypeLink, body);
}

// The bytes of a resource the world named: a compiled literal from the .rsc, else a file under the world's
// directory. `compiled` says which. With `large`, an empty file is a file too, and one too large to hold gives its path
// there and no bytes.
bool Game::fileBytes(const Value& file, std::string& name, Bytes& data, uint32_t& resId, uint8_t& kind, bool& compiled,
                     std::string* large) {
    compiled = false;
    // Snapshot live icons immediately so a later mutation cannot change an
    // already advertised picture. No persistent VM resource copy is needed.
    if ((file.tag() == Tag(0x0c) && file.immediateId() >= vm::Program::kIconCacheBase) ||
        vm::iconIsIcon(*interp_, file)) {
        if (!vm::iconFileBytes(*interp_, file, data)) return false;
        name.clear();
        resId = net::resId(data);
        kind = dmb::kKindIcon;
        return true;
    }
    if (file.tag() == Tag(0x0c) && rsc_) {
        uint32_t ord = file.immediateId();
        if (ord >= dmb_->resourceRefs.size()) return false;
        const auto& ref = dmb_->resourceRefs[ord];
        for (const auto& r : rsc_->resources) {
            if (r.resId != ref.resId) continue;
            auto sp = rsc_->bytes(r);
            data.assign(sp.begin(), sp.end());
            name = r.name;
            resId = r.resId;
            kind = ref.kind;
            compiled = true;
            return true;
        }
        return false;
    }
    if (!interp_->isFileValue(file)) return false;
    if (const std::string* given = interp_->givenName(file)) {
        name = *given;
        struct stat st;
        if (large && stat(interp_->filePath(file).c_str(), &st) == 0 && size_t(st.st_size) > kMaxDiskFile) {
            kind = kindForName(name);
            *large = interp_->filePath(file);
            return true;
        }
        data = givenBytes(interp_->filePath(file));
        if (data.empty()) return false;
        resId = net::resId(data);
        kind = kindForName(name);
        return true;
    }
    name = interp_->filePath(file);
    if (rsc_) {  // a runtime file() that names something the .rsc carries
        std::string norm = name;
        std::replace(norm.begin(), norm.end(), '\\', '/');
        for (const auto& r : rsc_->resources) {
            if (r.name != norm) continue;
            for (const auto& ref : dmb_->resourceRefs) {
                if (ref.resId != r.resId) continue;
                auto sp = rsc_->bytes(r);
                data.assign(sp.begin(), sp.end());
                resId = r.resId;
                kind = ref.kind;
                compiled = true;
                return true;
            }
        }
    }
    std::string full = contained(name);
    if (full.empty()) return false;
    struct stat st;
    if (stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
    kind = kindForName(name);
    if (size_t(st.st_size) > kMaxDiskFile) {
        if (large) *large = full;
        return large != nullptr;
    }
    if (!readAll(full, data) || (data.empty() && !large)) return false;
    resId = net::resId(data);
    return true;
}

void Game::browse(const Value& recv, const Value& body, const std::string& params) {
    std::string win = lower(browseWindowName(params));
    bool world = recv.tag() == Tag::World;
    // A file is not a browse message: the page travels as a resource offer that says what to do with it.
    if (interp_->isFileValue(body) || body.tag() == Tag(0x0c)) {
        if (pushFile(recv, body, "##action=browse_file;options=" + urlEncode(params)) && !win.empty()) {
            if (world)
                worldPopups_.insert(win);
            else
                for (Session* s : sessionsFor(recv)) s->popups.insert(win);
        }
        return;
    }
    std::string html;
    bool open = false;
    if (body.isString()) {
        html = std::string(body.str()->view());
        open = !html.empty();
    }
    Bytes frame = proto::encodeBrowse({html, params, !open});
    if (open && !win.empty() && world) worldPopups_.insert(win);
    for (Session* s : sessionsFor(recv)) {
        if (open && !win.empty() && !world) s->popups.insert(win);
        sendUi(*s, kTypeBrowse, frame);
    }
}

// ---- browse_rsc and files pushed to a control -------------------------------------------------------------

uint32_t Game::mintBytes(const Bytes& data, uint8_t kind, const std::string& name) {
    return mintKnown(net::resId(data), data, kind, name);
}

uint32_t Game::mintKnown(uint32_t resId, const Bytes& data, uint8_t kind, const std::string& name) {
    uint32_t base = uint32_t(dmb_->resourceRefs.size());
    if (auto it = mintAt_.find(resId); it != mintAt_.end()) return base + it->second;
    if (base + mint_.size() == 0xffff) mint_.push_back({0xffffffffu, 0, "", {}});
    mintAt_[resId] = uint32_t(mint_.size());
    mint_.push_back({resId, kind, name, data, {}, 0, uint32_t(std::time(nullptr))});
    if (cfg_.logText) log("mint kind=" + std::to_string(kind) + " bytes=" + std::to_string(data.size()));
    return base + uint32_t(mint_.size() - 1);
}

// Tells a client of the minted resources it has not heard of, as the 0x0e availability extension. The frame is filled in
// when it goes out: one that waits must not be passed by a later one, as a client counts the places of its list.
void Game::sendMintExtension(Session& s) {
    if (s.minted >= mint_.size()) return;
    sendUi(s, ft::ResourceList, {});
}

Game::FileNote::Stamp Game::stampOf(const struct stat& f) {
    return {f.st_ino, f.st_size, f.st_mtim.tv_sec, f.st_mtim.tv_nsec, f.st_ctim.tv_nsec};
}

// The wire ordinal of a resource and what an offer for it carries; mints it when the world read it off disk.
bool Game::resourceOrdinal(const Value& file, std::string& name, uint32_t& ord, uint32_t& resId, uint8_t& kind,
                           size_t& size) {
    // A world sends every player who joins the same files off its disk. One not written to since is not read again; a
    // file as young as the clock is coarse is not taken for finished.
    struct stat st{};
    const bool plain = interp_->isFileValue(file);
    std::string path, full;
    if (plain) {
        const std::string* given = interp_->givenName(file);
        path = interp_->filePath(file);
        name = given ? *given : path;
        full = given ? path : contained(path);
        auto it = fileNotes_.find(path);
        if (it != fileNotes_.end() && !full.empty() && stat(full.c_str(), &st) == 0 &&
            it->second.stamp == stampOf(st)) {
            ord = it->second.ord, resId = it->second.resId, kind = it->second.kind, size = it->second.size;
            return true;
        }
    }
    const bool stands = plain && !full.empty() && stat(full.c_str(), &st) == 0 && st.st_mtim.tv_sec + 2 < time(nullptr);
    if (!readOrdinal(file, name, ord, resId, kind, size)) return false;
    if (stands) fileNotes_[path] = {stampOf(st), ord, resId, kind, size};
    return true;
}

bool Game::readOrdinal(const Value& file, std::string& name, uint32_t& ord, uint32_t& resId, uint8_t& kind,
                       size_t& size) {
    Bytes data;
    bool compiled;
    std::string large;
    if (!fileBytes(file, name, data, resId, kind, compiled, &large)) return false;
    Minted copy;
    if (!large.empty()) {
        if (!largeCopy(large, copy)) return false;
        resId = copy.resId;
    } else if (data.empty() && !compiled) {
        return false;
    }
    size = large.empty() ? data.size() : copy.size;
    if (refAt_.empty())
        for (uint32_t i = 0; i < dmb_->resourceRefs.size(); i++) refAt_.try_emplace(dmb_->resourceRefs[i].resId, i);
    if (auto it = refAt_.find(resId); it != refAt_.end()) {  // the cache is by content: a copy is the compiled file
        ord = it->second;
        return true;
    }
    if (compiled) return false;
    if (!mintAt_.count(resId)) {
        if (mintedBytes_ + data.size() > kMaxDiskTotal) return false;
        mintedBytes_ += data.size();
    }
    const size_t before = mint_.size();
    ord = mintKnown(resId, data, kind, name);
    if (mint_.size() != before && copy.open) mint_.back().open = std::move(copy.open), mint_.back().size = copy.size;
    return true;
}

uint32_t Game::fileOrdinal(const Value& file) {
    std::string name;
    uint32_t ord, resId;
    uint8_t kind;
    size_t size;
    return resourceOrdinal(file, name, ord, resId, kind, size) ? ord : 0xffffffffu;
}

void Game::browseRsc(const Value& recv, const Value& file, const std::string& name) {
    std::string path;
    uint32_t ord, resId;
    uint8_t kind;
    size_t size;
    if (!resourceOrdinal(file, path, ord, resId, kind, size)) return;
    bool minted = ord >= dmb_->resourceRefs.size();
    // The one-argument form sends an empty cache name: the client names it by the file.
    Bytes frame = proto::encodeBrowseRscBatch({{{ord, name}}});
    bool world = recv.tag() == Tag::World;
    if (minted && world) return;  // a pushed file has no single client to extend the list of
    for (Session* s : sessionsFor(recv)) {
        if (minted) sendMintExtension(*s);
        sendUi(*s, kTypeBrowseRsc, frame);
    }
}

void Game::outputControl(const Value& recv, const std::string& value, const std::string& control) {
    Bytes body = proto::encodeOutput({value, control});
    for (Session* s : sessionsFor(recv)) sendUi(*s, kTypeOutput, body);
}

// A file too large to hold: it stays open while players are sent it, and they are sent what it has at that time. The id
// is that of its bytes now.
bool Game::largeFile(const std::string& path, RscFile& f) {
    auto open = std::make_shared<const OpenFile>(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
    struct stat st{};
    if (open->fd < 0 || fstat(open->fd, &st) != 0 || st.st_size > UINT32_MAX) {
        log("file " + path + " cannot be opened to be sent, or is over 4 GiB");
        return false;
    }
    const FileNote::Stamp stamp = stampOf(st);
    LargeFile& l = large_[path];
    if (const auto held = l.open.lock(); held && l.stamp.inode == stamp.inode) open = held;
    if (!l.stands || !(l.stamp == stamp)) {
        Bytes part(256u << 10);
        uint32_t id = net::kResIdStart;
        for (size_t at = 0, size = size_t(st.st_size); at < size; at += part.size()) {
            const size_t n = std::min(part.size(), size - at);
            if (!open->read(at, part.data(), n)) {
                log("file " + path + " cannot be read to be sent");
                l = {};
                return false;
            }
            id = net::resIdAdd(id, part.data(), n);
        }
        l.id = id, l.stamp = stamp, l.stands = st.st_mtim.tv_sec + 2 < time(nullptr);
    }
    l.open = open;
    f.id = l.id, f.size = uint32_t(st.st_size), f.open = std::move(open);
    return true;
}

// Copies a file too large to hold to a file without a name in the temporary folder: a resource keeps the bytes it had
// when the world named it, whatever becomes of the file.
bool Game::largeCopy(const std::string& path, Minted& m) {
    constexpr uint64_t kSpare = 256u << 20;  // left free on the disk
    const OpenFile from(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
    struct stat st{};
    if (from.fd < 0 || fstat(from.fd, &st) != 0 || st.st_size > UINT32_MAX) {
        log("file " + path + " cannot be opened to be sent, or is over 4 GiB");
        return false;
    }
    const size_t size = size_t(st.st_size);
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
    std::string name = (dir / "within-file-XXXXXX").string();
    struct statvfs fs{};
    const bool room = !ec && (::statvfs(dir.c_str(), &fs) != 0 || uint64_t(fs.f_bavail) * fs.f_frsize >= size + kSpare);
    auto to = std::make_shared<const OpenFile>(room ? ::mkostemp(name.data(), O_CLOEXEC) : -1);
    if (to->fd >= 0) ::unlink(name.c_str());
    Bytes part(256u << 10);
    uint32_t id = net::kResIdStart;
    bool ok = to->fd >= 0;
    for (size_t at = 0; ok && at < size; at += part.size()) {
        const size_t n = std::min(part.size(), size - at);
        ok = from.read(at, part.data(), n) && ::write(to->fd, part.data(), n) == ssize_t(n);
        id = net::resIdAdd(id, part.data(), n);
    }
    if (!ok) {
        log("file " + path + " not sent: no copy of it can be made in the temporary folder");
        return false;
    }
    m.resId = id, m.size = size, m.open = std::move(to);
    return true;
}

// Offers a file to the players recv names as a direct push with the given directive; the client asks for the bytes by
// their id. False when the file cannot be read, in which case nothing is sent.
bool Game::pushFile(const Value& recv, const Value& file, const std::string& params, const std::string* name) {
    std::string path, large;
    Bytes data;
    uint32_t resId;
    uint8_t kind;
    bool compiled;
    if (!fileBytes(file, path, data, resId, kind, compiled, &large)) return false;
    if (name) path = *name;
    Session::Transfer t;
    t.params = params;
    if (!large.empty()) {
        if (!largeFile(large, t.file)) return false;
    } else if (!fileById(resId, t.file)) {
        if (mintedBytes_ + data.size() > kMaxDiskTotal) {
            log("file " + path + " not sent: the files sent before take all the room there is");
            return false;
        }
        mintedBytes_ += data.size();
        pushed_.push_back({resId, kind, path, std::move(data), {}, 0, uint32_t(std::time(nullptr))});
        t.file = fileOf(pushed_.back());
    }
    t.file.kind = kind;
    t.file.name = path;
    for (Session* s : sessionsFor(recv)) queueTransfer(*s, t);
    return true;
}

// recv << ftp(file, name) and recv << run(file): the file is offered with the directive to save or to open it.
void Game::sendFile(const Value& recv, const Value& file, bool named, const std::string& name, bool run) {
    pushFile(recv, file, run ? "##action=run" : "##action=ftp", named ? &name : nullptr);
}

// output(file, "window.browser"): the file is that control's page.
void Game::outputFile(const Value& recv, const Value& file, const std::string& control) {
    pushFile(recv, file, "##action=output_file;window=" + control);
}

// ---- the skin ---------------------------------------------------------------------------------------------

namespace {
std::string leadTrim(const std::string& s, int& tabs) {
    size_t i = 0;
    tabs = 0;
    while (i < s.size() && (s[i] == '\t' || s[i] == ' ')) tabs += s[i] == '\t', i++;
    return s.substr(i);
}
}  // namespace

// Control id (lowercased) -> skin type (upper case) for every element of every window in the world's .dmf.
const std::map<std::string, std::string>& Game::skinControls() {
    if (skinIndexed_) return skinIndex_;
    skinIndexed_ = true;
    std::istringstream in(skinDmf_);
    std::string line;
    bool inWindow = false;
    std::string elem;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        int tabs;
        std::string t = leadTrim(line, tabs);
        if (tabs == 0) {
            inWindow = t.compare(0, 7, "window ") == 0;
            elem.clear();
            continue;
        }
        if (!inWindow) continue;
        if (t.compare(0, 4, "elem") == 0) {
            elem.clear();
            size_t q = t.find('"');
            if (q != std::string::npos) {
                size_t e = t.find('"', q + 1);
                if (e != std::string::npos) elem = t.substr(q + 1, e - q - 1);
            }
            continue;
        }
        if (!elem.empty() && t.compare(0, 4, "type") == 0) {
            size_t eq = t.find('=');
            if (eq == std::string::npos) continue;
            std::string v = t.substr(eq + 1);
            size_t a = v.find_first_not_of(" \t"), b = v.find_last_not_of(" \t");
            if (a == std::string::npos) continue;
            skinIndex_[lower(elem)] = upper(v.substr(a, b - a + 1));
        }
    }
    return skinIndex_;
}

void Game::winset(const Value& recv, const std::string& control, const std::string& params) {
    Bytes body = proto::encodeWinset({control, params});
    // What winexists should say afterwards: a control made browser-typed under a parent, or a window destroyed.
    bool isBrowser = false, parentNone = false, hasParent = false;
    std::string tok;
    for (size_t i = 0; i <= params.size(); i++) {
        if (i == params.size() || params[i] == ';' || params[i] == '&') {
            std::string t = lower(tok);
            t.erase(std::remove(t.begin(), t.end(), ' '), t.end());
            if (t == "type=browser") isBrowser = true;
            if (t == "parent=none")
                parentNone = true;
            else if (t.compare(0, 7, "parent=") == 0)
                hasParent = true;
            tok.clear();
        } else {
            tok += params[i];
        }
    }
    std::string id = lower(control);
    for (Session* s : sessionsFor(recv)) {
        if (!id.empty()) {
            if (parentNone) {
                s->dynControls.erase(id);
                for (auto it = s->dynControls.begin(); it != s->dynControls.end();)
                    it = it->first.compare(0, id.size() + 1, id + ".") == 0 ? s->dynControls.erase(it) : std::next(it);
            } else if (isBrowser && hasParent) {
                s->dynControls[id] = "BROWSER";
            }
        }
        sendUi(*s, kTypeWinset, body);
    }
}

void Game::winclone(const Value& recv, const std::string& templ, const std::string& clone) {
    Bytes body;
    proto::putStr(body, templ);
    proto::putStr(body, clone);
    auto it = skinControls().find(lower(templ));
    std::string type = it != skinControls().end() ? it->second : "MAIN";
    for (Session* s : sessionsFor(recv)) {
        s->dynControls[lower(clone)] = type;
        sendUi(*s, kTypeWinclone, body);
    }
}

void Game::winshow(const Value& recv, const std::string& window, bool show) {
    Bytes body;
    proto::putStr(body, window);
    body.push_back(show ? 1 : 0);
    for (Session* s : sessionsFor(recv)) sendUi(*s, kTypeWinshow, body);
}

// The skin's own answer, else the windows the world made: a browse() popup is a window ("MAIN") that only
// hides when closed, with a "BROWSER" child named browser.
std::string Game::winexists(const Value& player, const std::string& id) {
    if (id.empty()) return "";
    std::string key = lower(id);
    auto it = skinControls().find(key);
    if (it != skinControls().end()) return it->second;
    Session* s = sessionFor(player);
    if (s) {
        auto d = s->dynControls.find(key);
        if (d != s->dynControls.end()) return d->second;
    }
    std::string win = key, child;
    size_t dot = key.find('.');
    if (dot != std::string::npos) win = key.substr(0, dot), child = key.substr(dot + 1);
    if (!child.empty() && child != "browser") return "";
    bool open = worldPopups_.count(win) || (s && s->popups.count(win));
    if (!open) return "";
    return child.empty() ? "MAIN" : "BROWSER";
}

// ---- questions --------------------------------------------------------------------------------------------

// Winget, alert and input share one family of ids, MeasureText has its own.
size_t Game::askFamily(Pending::Kind k) { return k == Pending::Winget ? 0 : k == Pending::Measure ? 2 : 1; }

Game::Pending& Game::openPending(uint32_t ticket, const Session& s, Pending::Kind kind) {
    AskIds& ids = askIds_[askFamily(kind)];
    uint32_t id;
    if (ids.freed.empty()) {
        id = uint32_t(ids.ticket.size());
        ids.ticket.push_back(ticket);
    } else {
        id = *ids.freed.begin();
        ids.freed.erase(ids.freed.begin());
        ids.ticket[id] = ticket;
    }
    Pending& p = pending_[ticket];
    p.sess = s.id;
    p.kind = kind;
    p.wireId = id;
    p.asked = Clock::now();
    return p;
}

std::map<uint32_t, Game::Pending>::iterator Game::closePending(std::map<uint32_t, Pending>::iterator it) {
    AskIds& ids = askIds_[askFamily(it->second.kind)];
    ids.freed.insert(it->second.wireId);
    if (ids.freed.size() == ids.ticket.size()) ids = AskIds();
    return pending_.erase(it);
}

// The question of that id this session was asked and has not answered.
Game::Pending* Game::openQuestion(const Session& s, Pending::Kind kind, uint32_t id) {
    const AskIds& ids = askIds_[askFamily(kind)];
    if (id >= ids.ticket.size()) return nullptr;
    auto it = pending_.find(ids.ticket[id]);
    if (it == pending_.end()) return nullptr;
    Pending& p = it->second;
    const bool open = p.kind == kind && p.wireId == id && p.sess == s.id && p.poll.state == vm::QueryPoll::Pending;
    return open ? &p : nullptr;
}

uint32_t Game::askWinget(const Value& target, const std::string& control, const std::string& params) {
    return askControl(target, control, params, false);
}

// winexists is a winget with no property and the flag byte set; the client answers with the control's type.
uint32_t Game::askWinexists(const Value& target, const std::string& id) { return askControl(target, id, "", true); }

uint32_t Game::askControl(const Value& target, const std::string& control, const std::string& params, bool exists) {
    Session* s = sessionFor(target);
    if (!s) return 0;
    uint32_t tk = nextTicket_++;
    Pending& p = openPending(tk, *s, Pending::Winget);
    proto::Winget q;
    q.control = control;
    q.prop = params;
    q.reqId = p.wireId;
    q.hasFlag = exists;
    q.flag = 1;
    sendUi(*s, kTypeWinget, proto::encodeWinget(q));
    return tk;
}

uint32_t Game::askAlert(const vm::AlertQuery& q) {
    Session* s = sessionFor(q.client);
    if (!s) return 0;
    uint32_t tk = nextTicket_++;
    Pending& p = openPending(tk, *s, Pending::Alert);
    proto::AlertRequest r;
    r.id = p.wireId;
    r.message = q.message;
    r.title = q.title;
    r.buttons = {q.buttons[0], q.buttons[1], q.buttons[2]};
    sendUi(*s, kTypeAlert, proto::encodeAlertRequest(r));
    return tk;
}

uint32_t Game::askMeasureText(const Value& client, const std::string& text, const std::string& style, uint16_t width) {
    Session* s = sessionFor(client);
    if (!s) return 0;
    uint32_t tk = nextTicket_++;
    Pending& p = openPending(tk, *s, Pending::Measure);
    proto::MeasureTextRequest r;
    r.text = text;
    r.style = style;
    r.width = width;
    r.id = p.wireId;
    sendUi(*s, kTypeMeasureText, proto::encodeMeasureTextRequest(r));
    return tk;
}

uint32_t Game::askInput(const vm::InputQuery& q) {
    Session* s = sessionFor(q.client);
    if (!s) return 0;
    uint32_t tk = nextTicket_++;
    Pending& p = openPending(tk, *s, Pending::Input);
    // The list is not on the 0x62 itself; the client asks for it afterwards (0x64) and is answered on 0x3f.
    if (q.filterKind == kInputFilterList) {
        p.hasChoices = true;
        p.choices = q.choices;
        p.choiceValues = q.choiceValues;
    }
    proto::InputRequest r;
    r.title = q.title;
    r.def = dmEscapeDefault(q.def);
    r.message = q.message;
    r.typeMask = q.typeMask;
    r.filter = q.filter;
    r.filterKind = q.filterKind;
    r.id = p.wireId;
    sendUi(*s, kTypeInput, proto::encodeInputRequest(r));
    return tk;
}

vm::QueryPoll Game::pollQuery(uint32_t ticket) {
    auto it = pending_.find(ticket);
    if (it == pending_.end()) return {vm::QueryPoll::Refused, {}, {}};
    if (it->second.poll.state == vm::QueryPoll::Pending) return {};
    vm::QueryPoll out = std::move(it->second.poll);
    closePending(it);
    return out;
}

void Game::dropQuery(uint32_t ticket) {
    if (auto it = pending_.find(ticket); it != pending_.end()) closePending(it);
}

void Game::onWingetReply(Session& s, const proto::WingetReply& r) {
    Pending* const q = openQuestion(s, Pending::Winget, r.reqId);
    if (!q) return;
    Pending& p = *q;
    p.poll.state = vm::QueryPoll::Answered;
    p.poll.text = r.value;
}

void Game::onAlertReply(Session& s, const proto::AlertReply& r) {
    Pending* const q = openQuestion(s, Pending::Alert, r.id);
    if (!q) return;
    Pending& p = *q;
    p.poll.state = vm::QueryPoll::Answered;
    p.poll.text = r.answer;
}

void Game::onInputReply(Session& s, const proto::InputReply& r) {
    Pending* const q = openQuestion(s, Pending::Input, r.id);
    if (!q) return;
    Pending& p = *q;
    switch (r.kind) {
        case 4:
            p.poll.value = interp_->str(r.text);
            p.poll.state = vm::QueryPoll::Answered;
            break;  // verbatim
        case 2:
            p.poll.value = interp_->str(dmUnescapeClientText(r.text));
            p.poll.state = vm::QueryPoll::Answered;
            break;
        case 1:
            p.poll.value = Value::number(r.num);
            p.poll.state = vm::QueryPoll::Answered;
            break;
        case 0:
            if (r.refKind == kRefFile) {
                p.poll.value = givenValue(s, r.ref);
                p.poll.state = p.poll.value.isNull() ? vm::QueryPoll::Refused : vm::QueryPoll::Answered;
                break;
            }
            // The member a 0x0063 resolved; the null ref, or a ref with no resolve before it, is null.
            if (p.hasResolved && !(r.refKind == 0 && r.ref == kNullRef)) {
                p.poll.value = p.resolved;
                p.poll.state = vm::QueryPoll::Answered;
            } else {
                p.poll.state = vm::QueryPoll::Refused;
            }
            break;
        default: p.poll.state = vm::QueryPoll::Refused; break;  // a refusal, or a ref this server cannot name
    }
}

// ffff x ffff is the client's refusal.
void Game::onMeasureReply(Session& s, const proto::MeasureTextReply& r) {
    Pending* const q = openQuestion(s, Pending::Measure, r.id);
    if (!q) return;
    Pending& p = *q;
    if (r.width == 0xffff && r.height == 0xffff) {
        p.poll.state = vm::QueryPoll::Refused;
    } else {
        p.poll.state = vm::QueryPoll::Answered;
        p.poll.text = std::to_string(r.width) + "x" + std::to_string(r.height);
    }
}

std::string choiceText(const std::string& c) {
    return !c.empty() && (c[0] == '\\' || c[0] == '\'' || c[0] == '"') ? "\\" + c : c;
}

void Game::onPendingInput(Session& s) {
    const Pending* best = nullptr;
    uint32_t bestId = 0;
    for (auto& kv : pending_) {
        const Pending& p = kv.second;
        if (p.kind != Pending::Input || p.sess != s.id || !p.hasChoices || p.poll.state != vm::QueryPoll::Pending)
            continue;
        if (!best || p.wireId > bestId) best = &p, bestId = p.wireId;
    }
    if (!best) return;
    std::vector<std::string> out;
    for (const std::string& c : best->choices) out.push_back(choiceText(c));
    sendUi(s, kTypeVerbExpansion, proto::encodeVerbExpansionReply({out}));
}

// The c2s 0x0063 an `input() in list` pick sends: [choice\0][id u32][u32 0], the choice DM-escaped with each space
// written `-` and a trailing space.
void Game::onInputResolve(Session& s, const Bytes& body) {
    size_t n = 0;
    while (n < body.size() && body[n] != 0) n++;
    if (n + 9 > body.size()) return;
    std::string pick(body.begin(), body.begin() + n);
    uint32_t id = proto::le32(&body[n + 1]);
    Pending* p = openQuestion(s, Pending::Input, id);
    if (!p || !p->hasChoices) return;
    if (!pick.empty() && pick.back() == ' ') pick.pop_back();
    pick = dmUnescapeClientText(pick);
    auto dashed = [](std::string t) {
        t.erase(std::remove(t.begin(), t.end(), '\r'), t.end());
        std::replace(t.begin(), t.end(), ' ', '-');
        return t;
    };
    uint8_t kind = 0;
    uint32_t value = kNullRef;
    p->hasResolved = false;
    if (!pick.empty())
        for (size_t i = 0; i < p->choices.size() && i < p->choiceValues.size(); i++) {
            if (dashed(p->choices[i]) != pick) continue;
            p->hasResolved = true;
            p->resolved = p->choiceValues[i];
            kind = p->resolved.isString() ? 0x06 : 0x01;
            value = uint32_t(i);
            break;
        }
    Bytes b{kind};
    put32(b, value);
    put32(b, 0);
    sendUi(s, kTypeResolveReply, b);
}

// A MeasureText the player left unanswered stays, marked, until its task has seen it.
void Game::dropPending(const Session& s) {
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->second.sess != s.id) {
            ++it;
        } else if (it->second.kind == Pending::Measure && it->second.poll.state == vm::QueryPoll::Pending) {
            it->second.poll.state = vm::QueryPoll::Gone;
            ++it;
        } else {
            it = closePending(it);
        }
    }
}

// A client that never answers must not leak its entry.
void Game::sweepPending() {
    auto now = Clock::now();
    for (auto it = pending_.begin(); it != pending_.end();) {
        if (it->second.kind == Pending::Measure) {
            ++it;
            continue;
        }
        auto limit = it->second.kind == Pending::Winget ? std::chrono::seconds(30) : std::chrono::seconds(90);
        it = it->second.poll.state == vm::QueryPoll::Pending && now - it->second.asked > limit ? closePending(it)
                                                                                               : std::next(it);
    }
}

}  // namespace within::game
