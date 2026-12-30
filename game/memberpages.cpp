#include "memberpages.h"
#include <stdlib.h>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>
#include "vm/ops.h"

namespace within::game {

namespace {

constexpr uint32_t kOwn = 0x80000000u;   // marks the ids given out here
constexpr uint32_t kLastDay = 2932896u;  // 9999-12-31

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return s;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    c = char(c | 0x20);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

std::string unescape(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        const int hi = s[i] == '%' && i + 2 < s.size() ? hexDigit(s[i + 1]) : -1;
        const int lo = hi >= 0 ? hexDigit(s[i + 2]) : -1;
        if (lo >= 0) {
            out.push_back(char(hi * 16 + lo));
            i += 2;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

std::string dayText(uint32_t day) {
    const std::chrono::year_month_day d{std::chrono::sys_days{std::chrono::days{day}}};
    char b[16];
    std::snprintf(b, sizeof b, "%04d-%02u-%02u", int(d.year()), unsigned(d.month()), unsigned(d.day()));
    return b;
}

}  // namespace

bool asksByondAboutLinked(const std::string& url, std::string& ckey) {
    ckey.clear();
    const size_t scheme = url.find("://");
    if (scheme == std::string::npos) return false;
    const size_t at = scheme + 3, end = std::min(url.find_first_of("/?#\\", at), url.size());
    std::string host = lower(unescape(url.substr(at, end - at)));
    if (const size_t user = host.rfind('@'); user != std::string::npos) host.erase(0, user + 1);
    if (const size_t port = host.find(':'); port != std::string::npos) host.resize(port);
    while (!host.empty() && host.back() == '.') host.pop_back();
    if (host != "byond.com" && !host.ends_with(".byond.com")) return false;
    const std::string rest = url.substr(end);
    if (unescape(rest).find('@') == std::string::npos) return false;
    const std::string page = "/members/";
    if (lower(rest.substr(0, page.size())) == page)
        ckey = vm::ckeyOf(unescape(rest.substr(page.size(), rest.find_first_of("/?#", page.size()) - page.size())));
    return true;
}

MemberPages::~MemberPages() {
    std::error_code ec;
    if (!dir_.empty()) std::filesystem::remove_all(dir_, ec);
}

void MemberPages::add(const std::string& key, uint32_t createdDay) {
    std::lock_guard<std::mutex> hold(mutex_);
    members_[vm::ckeyOf(key)] = {key, createdDay <= kLastDay ? createdDay : 0};
}

uint32_t MemberPages::start(const vm::NetRequest& req) {
    std::string ckey;
    if (req.topic || !asksByondAboutLinked(req.url, ckey)) return next_ ? next_->start(req) : 0;
    const uint32_t id = kOwn | (++seq_ & ~kOwn);
    ready_[id] = answer(ckey);
    return id;
}

bool MemberPages::poll(uint32_t id, vm::NetReply& out) {
    if (!(id & kOwn)) {
        if (next_) return next_->poll(id, out);
        out = {};
        return true;
    }
    const auto it = ready_.find(id);
    out = it == ready_.end() ? vm::NetReply() : std::move(it->second);
    if (it != ready_.end()) ready_.erase(it);
    return true;
}

void MemberPages::cancel(uint32_t id) {
    if (id & kOwn)
        ready_.erase(id);
    else if (next_)
        next_->cancel(id);
}

vm::NetReply MemberPages::answer(const std::string& ckey) {
    Member m;
    {
        std::lock_guard<std::mutex> hold(mutex_);
        if (const auto it = members_.find(ckey); it != members_.end()) m = it->second;
    }
    if (!m.createdDay) return {};
    if (dir_.empty()) {
        std::error_code ec;
        std::string t = (std::filesystem::temp_directory_path(ec) / "within-members-XXXXXX").string();
        if (ec || !mkdtemp(t.data())) return {};
        dir_ = t;
    }
    const std::string path = dir_ + "/" + ckey + ".txt";
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << "general\n\tkey = \"" << m.key << "\"\n\tckey = \"" << ckey << "\"\n\tjoined = \"" << dayText(m.createdDay)
      << "\"\n";
    f.close();
    if (!f) return {};
    vm::NetReply r;
    r.kind = vm::NetReply::Http;
    r.status = 200;
    r.hops = {{{"Content-Type", "text/plain"}}};
    r.bodyPath = path;
    return r;
}

}  // namespace within::game
