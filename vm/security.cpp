#include "security.h"

#include <climits>
#include <cstdlib>
#include <cstring>
#include <vector>

#include <unistd.h>

namespace within::vm {

bool parseSecurityFlag(std::string_view flag, SecurityLevel& out) {
    if (flag == "-ultrasafe")
        out = SecurityLevel::Ultrasafe;
    else if (flag == "-safe")
        out = SecurityLevel::Safe;
    else if (flag == "-trusted")
        out = SecurityLevel::Trusted;
    else
        return false;
    return true;
}

const char* securityName(SecurityLevel l) {
    switch (l) {
        case SecurityLevel::Ultrasafe: return "ultrasafe";
        case SecurityLevel::Safe: return "safe";
        case SecurityLevel::Trusted: return "trusted";
    }
    return "ultrasafe";
}

namespace {

// "." and ".." and repeated slashes folded away, with no look at the disk.
std::string lexicalNormal(const std::string& p) {
    std::vector<std::string> parts;
    size_t i = 0;
    while (i <= p.size()) {
        size_t j = p.find('/', i);
        if (j == std::string::npos) j = p.size();
        std::string seg = p.substr(i, j - i);
        if (seg == "..") {
            if (!parts.empty()) parts.pop_back();
        } else if (!seg.empty() && seg != ".") {
            parts.push_back(seg);
        }
        i = j + 1;
    }
    std::string out;
    for (const std::string& s : parts) out += "/" + s;
    return out.empty() ? "/" : out;
}

}  // namespace

std::string diskViolation(SecurityLevel l, const std::string& path) {
    if (l == SecurityLevel::Trusted) return {};
    char buf[PATH_MAX];
    std::string cwd = getcwd(buf, sizeof buf) ? buf : "/";
    std::string abs = !path.empty() && path[0] == '/' ? path : cwd + "/" + path;
    std::string msg = "Safety violation: tried to access '" + abs + "' outside of current directory.";
    if (l == SecurityLevel::Ultrasafe) return msg;
    std::string root = realpath(cwd.c_str(), buf) ? buf : cwd;
    std::string at = realpath(abs.c_str(), buf) ? std::string(buf) : lexicalNormal(abs);
    bool inside = at == root || (at.size() > root.size() && at.compare(0, root.size(), root) == 0 &&
                                 (at[root.size()] == '/' || root == "/"));
    return inside ? std::string() : msg;
}

std::string takeSecretEnv(const char* name) {
    char* v = std::getenv(name);
    if (!v) return {};
    std::string out(v);
    // unsetenv drops the pointer only; the text itself stays readable in /proc/self/environ.
    explicit_bzero(v, std::strlen(v));
    unsetenv(name);
    return out;
}

void wipe(std::string& s) {
    if (!s.empty()) explicit_bzero(s.data(), s.size());
    s.clear();
}

}  // namespace within::vm
