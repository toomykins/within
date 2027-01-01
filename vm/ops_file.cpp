// fcopy, text2file, fdel, flist and fcopy_rsc on the world's disk, and shell(). Paths are used as given: the host
// starts in the world directory. Every disk path and every program is first put to the security level (security.h).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <system_error>

#include <sys/stat.h>
#include <sys/wait.h>

#include "host.h"
#include "icon.h"
#include "opcodes.h"
#include "ops.h"

namespace within::vm {

namespace {

namespace fs = std::filesystem;

std::string pathOf(Interp& in, const Value& v) {
    if (const dmb::RscResource* r = in.prog.resourceOf(v)) return r->name;
    if (in.isFileValue(v)) return in.filePath(v);
    return v.isNull() ? std::string() : in.toText(v);
}

std::string slashes(std::string p) {
    std::replace(p.begin(), p.end(), '\\', '/');
    return p;
}

// fcopy(Src, Dst): Dst is created or truncated first, so a source that cannot be read still leaves it empty.
Status opFCopy(Interp& in, Frame& f, const Ins&) {
    Value dst = f.pop(), src = f.pop();
    if (src.isNull() || in.givenName(dst)) return in.raise(f, "bad file");
    std::string dstName = slashes(pathOf(in, dst));
    if (Status s = in.checkDisk(f, dstName); s != Status::Ok) return s;
    if (!iconIsIcon(in, src) && !in.prog.resourceOf(src))
        if (Status s = in.checkDisk(f, slashes(pathOf(in, src))); s != Status::Ok) return s;
    if (dstName.empty()) {
        f.push(Value::number(0));
        return Status::Ok;
    }
    std::error_code ec;
    fs::path dp(dstName);
    if (dp.has_parent_path()) fs::create_directories(dp.parent_path(), ec);
    std::ofstream out(dstName, std::ios::binary | std::ios::trunc);
    if (!out) {
        f.push(Value::number(0));
        return Status::Ok;
    }
    std::vector<uint8_t> data;
    bool ok = fileBytesOf(in, src, data);
    if (ok) out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    f.push(Value::number(ok && out ? 1.0f : 0.0f));
    return Status::Ok;
}

// text2file(Text, File): appends Text and a newline.
Status opText2File(Interp& in, Frame& f, const Ins&) {
    Value file = f.pop(), text = f.pop();
    if (in.prog.resourceOf(file) || in.givenName(file)) {  // a resource is not written to
        f.push(Value::number(0));
        return Status::Ok;
    }
    std::string name = slashes(pathOf(in, file));
    if (Status s = in.checkDisk(f, name); s != Status::Ok) return s;
    std::error_code ec;
    if (fs::path(name).has_parent_path()) fs::create_directories(fs::path(name).parent_path(), ec);
    std::ofstream out(name, std::ios::binary | std::ios::app);
    bool ok = bool(out);
    if (ok) {
        out << in.toText(text) << '\n';
        ok = bool(out);
    }
    f.push(Value::number(ok ? 1.0f : 0.0f));
    return Status::Ok;
}

// fdel(File): a file, an empty directory, or a whole directory named with a trailing slash.
Status opFDel(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (in.prog.resourceOf(v) || in.givenName(v)) return in.raise(f, "bad file");
    std::error_code ec;
    std::string p = slashes(pathOf(in, v));
    if (!p.empty())
        if (Status s = in.checkDisk(f, p); s != Status::Ok) return s;
    bool ok = false;
    if (!p.empty() && p.back() == '/') {  // a directory named with its slash goes with everything in it
        ok = fs::is_directory(p, ec) && fs::remove_all(p, ec) > 0 && !ec;
    } else if (!p.empty()) {
        ok = fs::remove(p, ec) && !ec;
        if (ok) saveForget(in, p);
    }
    f.push(Value::number(ok ? 1.0f : 0.0f));
    return Status::Ok;
}

// flist(Path): a trailing "/" lists that directory; otherwise the last segment is a name prefix inside its parent.
// Directory entries carry a trailing "/".
Status opFList(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    Value out = makeList(in);
    std::string name = in.prog.resourceOf(v) ? std::string() : slashes(pathOf(in, v));  // a resource lists as ""
    if (!in.prog.resourceOf(v))
        if (Status s = in.checkDisk(f, name); s != Status::Ok) return s;
    std::string dir = name, prefix;
    if (name.empty() || name.back() != '/') {
        size_t i = name.rfind('/');
        dir = i == std::string::npos ? std::string() : name.substr(0, i + 1);
        prefix = i == std::string::npos ? name : name.substr(i + 1);
    }
    std::error_code ec;
    std::vector<std::string> names;
    for (const auto& e : fs::directory_iterator(dir.empty() ? "." : dir, ec)) {
        std::string n = e.path().filename().string();
        if (!prefix.empty() && n.compare(0, prefix.size(), prefix) != 0) continue;
        if (e.is_directory(ec)) n += "/";
        names.push_back(std::move(n));
    }
    for (const std::string& n : names) out.list()->append(in.str(n));
    f.push(std::move(out));
    return Status::Ok;
}

// fcopy_rsc(File): what the file holds now as a resource, an /icon as a derived-icon resource; null when there is no
// such file.
Status opFCopyRsc(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (iconIsIcon(in, v)) {
        Value r = iconAsResource(in, v);
        if (in.prog.isResource(r) && r.immediateId() >= Program::kIconCacheBase) in.copiedIcons.insert(r.immediateId());
        f.push(std::move(r));
        return Status::Ok;
    }
    bool ok = in.prog.resourceOf(v) != nullptr || (in.prog.isResource(v) && v.immediateId() >= Program::kIconCacheBase);
    if (!ok && (v.isString() || in.isFileValue(v))) {
        if (Status s = in.checkDisk(f, slashes(pathOf(in, v))); s != Status::Ok) return s;
        std::error_code ec;
        ok = fs::exists(slashes(pathOf(in, v)), ec);
    }
    if (ok && v.isString()) v = in.fileValue(slashes(pathOf(in, v)));
    if (ok && in.isFileValue(v)) v = fileAsIcon(in, v);
    if (ok && in.isFileValue(v)) {
        v = copiedFile(in, v);
        in.copiedFiles.insert(v.immediateId());
    }
    f.push(ok ? std::move(v) : Value());
    return Status::Ok;
}

// shell(Command): the command's exit status, or null when the shell did not find it or it was killed. Anything
// but text runs nothing and answers 0.
Status opShell(Interp& in, Frame& f, const Ins&) {
    Value cmd = f.pop();
    if (Status s = in.checkShell(f); s != Status::Ok) return s;
    if (!cmd.isString()) {
        f.push(Value::number(0));
        return Status::Ok;
    }
    std::fflush(nullptr);
    int st = std::system(std::string(cmd.str()->view()).c_str());
    if (st == -1 || !WIFEXITED(st) || WEXITSTATUS(st) == 127)
        f.push(Value());
    else
        f.push(Value::number(static_cast<float>(WEXITSTATUS(st))));
    return Status::Ok;
}

// shell() with no argument asks whether shell() may be used at all.
Status opShellAllowed(Interp& in, Frame& f, const Ins&) {
    bool ok = in.security == SecurityLevel::Trusted;
    f.condFlag = ok;
    f.push(Value::number(ok ? 1.0f : 0.0f));
    return Status::Ok;
}

// Whether ftp()/run() accept the value as a file: null, text, a resource and a plain datum, but not a number, list,
// type or proc path, an atom, the world, /savefile, /image or /vector.
bool isFileLike(Interp& in, const Value& v) {
    if (v.isNull() || v.isString()) return true;
    if (static_cast<uint8_t>(v.tag()) == 0x0c || in.isFileValue(v)) return true;
    if (!v.isHeap() || v.isList() || v.tag() != Tag::Datum) return false;
    for (int t = in.typeOf(v); t >= 0; t = in.prog.types[static_cast<size_t>(t)]->parent) {
        const std::string& p = in.prog.types[static_cast<size_t>(t)]->path;
        if (p == "/savefile" || p == "/image" || p == "/mutable_appearance" || p == "/vector") return false;
    }
    return true;
}

// target << ftp(File, Name) and target << run(File): the file is offered to the target's client. Without a
// client there is no one to send to, so they only check.
template <int Args>
Status opSendFile(Interp& in, Frame& f, const Ins&) {
    Value name;
    if constexpr (Args == 3) name = f.pop();
    Value file = f.pop();
    Value target = f.pop();
    if (!isFileLike(in, file)) return in.raise(f, "bad file");
    if (file.isNull() || !in.host) return Status::Ok;
    if (file.isString()) file = in.fileValue(std::string(file.str()->view()));
    in.host->sendFile(target, file, !name.isNull(), name.isNull() ? std::string() : in.toText(name), Args == 2);
    return Status::Ok;
}

}  // namespace

// The bytes a file argument stands for: an icon object, a resource of the world, or a file on disk.
bool fileBytesOf(Interp& in, const Value& src, std::vector<uint8_t>& data) {
    if (std::vector<uint8_t> bytes; iconFileBytes(in, src, bytes)) {
        data = std::move(bytes);
        return true;
    }
    if (const dmb::RscResource* r = in.prog.resourceOf(src); r && in.prog.rsc) {
        auto sp = in.prog.rsc->bytes(*r);
        data.assign(sp.begin(), sp.end());
        return true;
    }
    std::string name = slashes(pathOf(in, src));
    struct stat st;
    if (stat(name.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return false;
    std::ifstream is(name, std::ios::binary);
    if (!is) return false;
    data.assign(std::istreambuf_iterator<char>(is), std::istreambuf_iterator<char>());
    return true;
}

// The byte size of a file() (null when it is not on disk) or of a resource; 0 for anything else not text or a list.
bool fileLength(Interp& in, const Value& v, Value& out) {
    if (in.isFileValue(v)) {
        struct stat st;  // stat's own size, so a directory reads as its inode size
        out = stat(slashes(in.filePath(v)).c_str(), &st) == 0 ? Value::number(static_cast<float>(st.st_size)) : Value();
        return true;
    }
    if (!in.prog.isResource(v)) return false;
    if (const dmb::RscResource* r = in.prog.resourceOf(v)) {
        out = Value::number(static_cast<float>(r->length));
        return true;
    }
    std::vector<uint8_t> data;  // a derived icon: its encoded size
    out = Value::number(fileBytesOf(in, v, data) ? static_cast<float>(data.size()) : 0.0f);
    return true;
}

void registerFileOps() {
    Interp::registerOp(0x08, opSendFile<3>, "FTP");
    Interp::registerOp(0x09, opSendFile<2>, "RUN");
    Interp::registerOp(0x98, opShell, "SHELL");
    Interp::registerOp(0xd9, opShellAllowed, "SHELLOK");
    Interp::registerOp(0x9b, opFCopy, "FCOPY");
    Interp::registerOp(0x99, opText2File, "TEXT2FILE");
    Interp::registerOp(0xb4, opFDel, "FDEL");
    Interp::registerOp(0xac, opFList, "FLIST");
    Interp::registerOp(0xd7, opFCopyRsc, "FCOPYRSC");
}

}  // namespace within::vm
