#include <dlfcn.h>
#include <sys/stat.h>

#include <cstdlib>
#include <mutex>
#include <unordered_map>

#include "core/devenv.h"
#include "ops.h"

namespace within::vm {

namespace {

std::string libraryFile(const std::string& name) { return name.find('.') == std::string::npos ? name + ".so" : name; }

std::string libraryPath(const std::string& file) {
    if (!file.empty() && file[0] != '/' && file.find("..") == std::string::npos) {
        const char* home = std::getenv("HOME");
        if (home && *home) {
            std::string p = std::string(home) + "/.byond/bin/" + file;
            struct stat st;
            if (stat(p.c_str(), &st) == 0 && !S_ISDIR(st.st_mode)) return p;
        }
    }
    return file;
}

// A failed dlopen is remembered as a null handle, like a good one: the library is not tried again.
void* openLibrary(const std::string& file) {
    static std::mutex mu;
    static std::unordered_map<std::string, void*> libs;
    std::lock_guard<std::mutex> g(mu);
    auto it = libs.find(file);
    if (it != libs.end()) return it->second;
    void* h = dlopen(libraryPath(file).c_str(), RTLD_NOW | RTLD_LOCAL);
    libs.emplace(file, h);
    return h;
}

std::string parseSymbol(std::string name, bool& byondApi) {
    byondApi = false;
    size_t at = 0;
    while (at < name.size() && name[at] == '@') at++;
    name.erase(0, at);
    size_t colon = name.rfind(':');
    if (colon != std::string::npos) {
        std::string opts = name.substr(0, colon);
        size_t pos = 0;
        while (pos <= opts.size()) {
            size_t comma = opts.find(',', pos);
            std::string o = opts.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            if (o == "byond") byondApi = true;
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
        name.erase(0, colon + 1);
    }
    return name;
}

// A result is text: bytes that are not valid UTF-8 are taken as Latin-1.
std::string repairLatin1(const char* s) {
    std::string out;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(s); *p;) {
        unsigned char c = *p;
        int n = c < 0x80                   ? 1
                : (c >= 0xC2 && c <= 0xDF) ? 2
                : (c >= 0xE0 && c <= 0xEF) ? 3
                : (c >= 0xF0 && c <= 0xF4) ? 4
                                           : 0;
        bool ok = n > 0;
        for (int k = 1; ok && k < n; k++) ok = (p[k] & 0xC0) == 0x80;
        if (ok && n == 3) {
            unsigned cp = ((c & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F);
            ok = cp >= 0x800 && (cp < 0xD800 || cp > 0xDFFF);
        } else if (ok && n == 4) {
            unsigned cp = ((c & 0x07) << 18) | ((p[1] & 0x3F) << 12) | ((p[2] & 0x3F) << 6) | (p[3] & 0x3F);
            ok = cp >= 0x10000 && cp <= 0x10FFFF;
        }
        if (ok) {
            out.append(reinterpret_cast<const char*>(p), n);
            p += n;
        } else {
            if (c < 0x80)
                out.push_back(static_cast<char>(c));
            else {
                out.push_back(static_cast<char>(0xC0 | (c >> 6)));
                out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
            }
            p++;
        }
    }
    return out;
}

Status callExt(Interp& in, Frame& f, const Value& lib, const Value& fn, std::vector<Value>& args) {
    if (Status s = in.checkCallExt(f); s != Status::Ok) return s;
    if (!lib.isString()) return in.raise(f, "call_ext() must have a library name");
    if (!fn.isString()) return in.raise(f, "no function name");
    std::string file = libraryFile(std::string(lib.str()->view()));
    bool byondApi;
    std::string name = parseSymbol(std::string(fn.str()->view()), byondApi);
    void* h = openLibrary(file);
    if (!h) {
        const char* root = devEnv("WITHIN_BYOND");
        return in.raiseText(
            f, (root ? std::string(root) + "/bin/" : std::string()) + "libbyond.so: undefined symbol: " + name);
    }
    dlerror();
    void* sym = dlsym(h, name.c_str());
    if (!sym) {
        const char* e = dlerror();
        return in.raiseText(f, e ? e : "dlsym failed");
    }
    if (byondApi)
        return in.raiseText(
            f, fn.str()->view().data() + std::string(": byondapi calling convention is not supported by this engine"));
    // Only a string argument reaches the library; every other value is the empty string.
    std::vector<std::string> txt;
    for (const Value& a : args) txt.push_back(a.isString() ? std::string(a.str()->view()) : std::string());
    std::vector<const char*> argv;
    for (const std::string& s : txt) argv.push_back(s.c_str());
    using Fn = const char* (*)(int, const char**);
    const char* r = reinterpret_cast<Fn>(sym)(static_cast<int>(argv.size()), argv.empty() ? nullptr : argv.data());
    f.push(in.str(r ? repairLatin1(r) : std::string()));
    return Status::Ok;
}

Status opCallExt(Interp& in, Frame& f, const Ins& i) {
    std::vector<Value> args = takeArgs(f, i.a, nullptr);
    Value fn = f.pop(), lib = f.pop();
    return callExt(in, f, lib, fn, args);
}

Status opCallExtArglist(Interp& in, Frame& f, const Ins&) {
    Value al = f.pop(), fn = f.pop(), lib = f.pop();
    std::vector<Value> args;
    if (al.isList())
        for (const Value& v : *al.list()) args.push_back(v);
    return callExt(in, f, lib, fn, args);
}

}  // namespace

void registerCallExtOps() {
    reg(0x116, opCallExt, "CALL_EXT");
    reg(0x117, opCallExtArglist, "CALL_EXT_ARGLIST");
}

}  // namespace within::vm
