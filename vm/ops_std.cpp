// The standard library: the builtins that are one opcode each.
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <sys/stat.h>
#include <random>
#include <cstdio>
#include <cstring>
#include <ctime>

#include "hash.h"
#include "host.h"
#include "opcodes.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

std::string ckeyOf(std::string_view s) {
    std::string o;
    for (unsigned char c : s) {
        if (c >= 'A' && c <= 'Z') c = static_cast<unsigned char>(c + 32);
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '@') o += static_cast<char>(c);
    }
    return o;
}

namespace {

std::string textOf(Interp& in, const Value& v) { return v.isNull() ? std::string() : in.toText(v); }

Status opNop(Interp&, Frame&, const Ins&) { return Status::Ok; }

void dropN(Frame& f, uint32_t n) {
    while (n-- && f.sp) (void)f.pop();
}

// ---- prompts and the client surface: nothing is attached, so they consume and answer null ----------

template <uint32_t N>
Status opDrop(Interp&, Frame& f, const Ins&) {
    dropN(f, N);
    return Status::Ok;
}
template <uint32_t N>
Status opDropNull(Interp&, Frame& f, const Ins&) {
    dropN(f, N);
    f.push(Value());
    return Status::Ok;
}
// statpanel(name): opens the panel and says whether the client is looking at it.
Status opStatPanelActive(Interp& in, Frame& f, const Ins&) {
    Value name = f.pop();
    f.condFlag = false;
    if (!in.statRecords()) return Status::Ok;
    int idx = in.statOpen(textOf(in, name));
    f.condFlag = in.statActive(idx);
    in.stat.cur = idx;  // later stat() rows go to the panel last named, shown or not
    return Status::Ok;
}
// stat(label, value): a row on the panel last opened, or on the unnamed one when none was.
Status opStat(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    Value label = f.pop();
    if (!in.statRecords()) return Status::Ok;
    if (in.stat.cur < 0) in.stat.cur = in.statOpen("");
    in.stat.panels[size_t(in.stat.cur)].rows.push_back({textOf(in, label), std::move(v)});
    return Status::Ok;
}
// statpanel(panel, label, value): the same row on a named panel. A list value is one row per element.
Status opStatPanel3(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    Value label = f.pop();
    Value panel = f.pop();
    f.push(Value::number(0));
    if (!in.statRecords()) return Status::Ok;
    auto& rows = in.stat.panels[size_t(in.statOpen(textOf(in, panel)))].rows;
    std::string lab = textOf(in, label);
    if (v.isList()) {
        for (const Value& e : *v.list()) rows.push_back({lab, e});
    } else {
        rows.push_back({lab, std::move(v)});
    }
    return Status::Ok;
}

// ---- types ----------------------------------------------------------------------------------------

int typeFrom(Interp& in, const Value& v) {
    if (v.tag() == Tag::DatumType) return static_cast<int>(v.immediateId());
    if (v.isString()) return in.prog.typeByPath(v.str()->view());
    return -1;
}

bool subtype(Interp& in, int t, int anc) {
    for (; t >= 0; t = in.prog.types[static_cast<size_t>(t)]->parent)
        if (t == anc) return true;
    return false;
}

Status opIsPath1(Interp&, Frame& f, const Ins&) {
    Value v = f.pop();
    f.condFlag = v.tag() == Tag::DatumType || v.tag() == Tag(0x28);  // the text of a path is not one
    f.push(boolv(f.condFlag));
    return Status::Ok;
}
Status opIsPath2(Interp& in, Frame& f, const Ins&) {
    Value ty = f.pop(), v = f.pop();
    int a = v.tag() == Tag::DatumType ? typeFrom(in, v) : -1;
    int b = ty.tag() == Tag::DatumType || (ty.isHeap() && !ty.isString() && !ty.isList()) ? in.typeOf(ty) : -1;
    f.condFlag = (a >= 0 && b >= 0 && subtype(in, a, b)) || (v.tag() == Tag(0x28) && ty.tag() == Tag(0x28));
    f.push(boolv(f.condFlag));
    return Status::Ok;
}
Status opText2Path(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    const std::string_view s = v.isString() ? v.str()->view() : std::string_view();
    if (s.find("/proc/") != std::string_view::npos || s.find("/verb/") != std::string_view::npos) {
        int p = in.prog.procByPath(s);
        f.push(p >= 0 ? Value::immediate(Tag(0x26), static_cast<uint32_t>(p)) : Value());
        return Status::Ok;
    }
    int t = v.isString() && s != "/world" ? in.prog.typeByPath(s) : -1;
    f.push(t >= 0 ? in.typeValue(t) : Value());
    return Status::Ok;
}

// typesof: each type's subtree in the type table's order, a pre-order walk over children by ordinal.
void walkKids(Interp& in, int t, List* out, std::vector<char>& seen) {
    if (!seen[static_cast<size_t>(t)]) {
        seen[static_cast<size_t>(t)] = 1;
        out->append(in.typeValue(t));
    }
    for (int c : in.typeKids(t)) walkKids(in, c, out, seen);
}

Status opTypesof(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    std::vector<Value> a(n);
    for (uint32_t k = n; k-- > 0;) a[k] = f.pop();
    Value r = makeList(in);
    std::vector<char> seen(static_cast<size_t>(in.prog.typeCount()), 0);
    for (const Value& v : a) {
        int t = typeFrom(in, v);
        if (t < 0 && v.isString()) {  // typesof("/T/proc"): the procs declared under that path, in declaration order
            std::string_view base = v.str()->view();
            if (base.size() > 5 &&
                (base.substr(base.size() - 5) == "/proc" || base.substr(base.size() - 5) == "/verb")) {
                for (size_t k = 0; k < in.prog.procs.size(); ++k) {
                    const std::string& pp = in.prog.procs[k]->path;
                    if (pp.size() > base.size() + 1 && pp.compare(0, base.size(), base) == 0 &&
                        pp[base.size()] == '/' && pp.find('/', base.size() + 1) == std::string::npos)
                        r.list()->append(Value::immediate(Tag(0x26), static_cast<uint32_t>(k)));
                }
                continue;
            }
        }
        if (t < 0 && v.isHeap() && !v.isString() && !v.isList()) t = in.typeOf(v);
        if (t < 0) continue;
        static const std::set<std::string_view> kNoTree = {"/client", "/savefile", "/alist",
                                                           "/callee", "/vector",   "/pixloc"};
        if (!kNoTree.count(in.prog.types[size_t(t)]->path)) walkKids(in, t, r.list(), seen);
    }
    f.push(std::move(r));
    return Status::Ok;
}

Status opIsMovable(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    int t = v.tag() == Tag::DatumType ? -1 : in.typeOf(v);
    f.condFlag = t >= 0 && in.prog.types[static_cast<size_t>(t)]->movable;
    return Status::Ok;
}

const DmString* procNameOf(Interp& in, const Value& v);

Status opHasCall(Interp& in, Frame& f, const Ins&) {
    Value name = f.pop(), recv = f.pop();
    int t = in.typeOf(recv);
    bool r = false;
    if (t >= 0 && name.isString()) {
        const DmString* n = procNameOf(in, name);
        r = n && (in.grantedVerb(recv, n) || in.prog.findCallable(t, n));
    }
    f.push(boolv(r));
    return Status::Ok;
}

Status opRef(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    char buf[32];
    uint32_t id = in.refWordOf(v);
    std::snprintf(buf, sizeof buf, "[0x%x]", id);
    f.push(in.str(buf));
    return Status::Ok;
}

// ---- text -----------------------------------------------------------------------------------------

Status opCkey(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    f.push(v.isString() && v.str()->len() ? in.str(ckeyOf(v.str()->view())) : Value());
    return Status::Ok;
}
// ckeyEx keeps case and punctuation, dropping whitespace and control characters.
Status opCkeyEx(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (!v.isString() || v.str()->len() == 0) {
        f.push(Value());
        return Status::Ok;
    }
    std::string o;
    for (unsigned char c : v.str()->view())
        if (std::isalnum(c) || c == '-' || c == '_' || c == '@') o += static_cast<char>(c);
    f.push(in.str(o));
    return Status::Ok;
}

// Where the web address ends whose "://" is at `k`; k when there is none.
size_t addressEnd(std::string_view s, size_t k) {
    const auto alnum = [&](size_t p) { return std::isalnum(static_cast<unsigned char>(s[p])) != 0; };
    if (s.substr(k, 3) != "://" || !k || !alnum(k - 1)) return k;
    size_t e = k + 3;
    while (e < s.size() && !std::strchr(" \t\n\v\f\r\"'()<>[\\]", s[e])) ++e;
    while (e > k + 3 && !alnum(e - 1) && s[e - 1] != '/' && static_cast<unsigned char>(s[e - 1]) < 0x80) --e;
    return e > k + 3 ? e : k;
}

std::string htmlEncode(std::string_view s) {
    std::string o;
    size_t address = 0;  // an `&` before this is part of an address, and stays
    for (size_t k = 0; k < s.size(); ++k) {
        const char c = s[k];
        if (c == ':' && k >= address) address = addressEnd(s, k);
        switch (c) {
            case '&': o += k < address ? "&" : "&amp;"; break;
            case '<': o += "&lt;"; break;
            case '>': o += "&gt;"; break;
            case '"': o += "&#34;"; break;
            case '\'': o += "&#39;"; break;
            default: o += c;
        }
    }
    return o;
}
// Drops the format markers an interpolated value carries (0xff and its selector byte).
std::string stripMarkers(std::string_view s) {
    std::string o;
    for (size_t k = 0; k < s.size(); ++k) {
        if (static_cast<unsigned char>(s[k]) == kFmtMarker && k + 1 < s.size()) {
            ++k;
            continue;
        }
        o += s[k];
    }
    return o;
}

Status opHtmlEncode(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    f.push(in.str(htmlEncode(stripMarkers(labelOf(in, v)))));
    return Status::Ok;
}
Status opHtmlDecode(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    std::string s = stripNameMacros(labelOf(in, v));
    // One pass, left to right: "&amp;lt;" must come out as "&lt;".
    std::string o;
    static const std::unordered_map<std::string_view, unsigned> ents = {
        {"quot", 34},    {"amp", 38},     {"apos", 39},    {"lt", 60},      {"gt", 62},      {"nbsp", 32},
        {"AElig", 198},  {"Aacute", 193}, {"Acirc", 194},  {"Agrave", 192}, {"Aring", 197},  {"Atilde", 195},
        {"Auml", 196},   {"Ccedil", 199}, {"Eacute", 201}, {"Ecirc", 202},  {"Egrave", 200}, {"Euml", 203},
        {"Iacute", 205}, {"Icirc", 206},  {"Igrave", 204}, {"Iuml", 207},   {"Ntilde", 209}, {"Oacute", 211},
        {"Ocirc", 212},  {"Ograve", 210}, {"Oslash", 216}, {"Otilde", 213}, {"Ouml", 214},   {"THORN", 222},
        {"Uacute", 218}, {"Ucirc", 219},  {"Ugrave", 217}, {"Uuml", 220},   {"Yacute", 221}, {"aacute", 225},
        {"acirc", 226},  {"agrave", 224}, {"aring", 229},  {"atilde", 227}, {"auml", 228},   {"ccedil", 231},
        {"cent", 162},   {"copy", 169},   {"curren", 164}, {"deg", 176},    {"divide", 247}, {"eacute", 233},
        {"ecirc", 234},  {"egrave", 232}, {"eth", 240},    {"euml", 235},   {"iacute", 237}, {"icirc", 238},
        {"iexcl", 161},  {"igrave", 236}, {"iquest", 191}, {"iuml", 239},   {"laquo", 171},  {"micro", 181},
        {"middot", 183}, {"ntilde", 241}, {"oacute", 243}, {"ocirc", 244},  {"ograve", 242}, {"oslash", 248},
        {"otilde", 245}, {"ouml", 246},   {"para", 182},   {"plusmn", 177}, {"pound", 163},  {"raquo", 187},
        {"reg", 174},    {"sect", 167},   {"szlig", 223},  {"thorn", 254},  {"times", 215},  {"uacute", 250},
        {"ucirc", 251},  {"ugrave", 249}, {"uuml", 252},   {"yacute", 253}, {"yen", 165},    {"yuml", 255}};
    for (size_t k = 0; k < s.size();) {
        bool hit = false;
        const size_t end = s[k] == '&' ? s.find(';', k) : std::string::npos;
        if (end != std::string::npos && end - k <= 12) {
            const std::string name = s.substr(k + 1, end - k - 1);
            unsigned cp = 0;
            if (name.size() > 1 && name[0] == '#') {
                const bool hex = name[1] == 'x';
                const char* from = name.c_str() + (hex ? 2 : 1);
                char* stop = nullptr;
                if (std::isxdigit(static_cast<unsigned char>(*from)))
                    cp = static_cast<unsigned>(std::strtoul(from, &stop, hex ? 16 : 10));
                if (!stop || *stop || cp < 32 || cp > 255 || (cp > 126 && cp < 160)) cp = 0;
                if (cp == 160) cp = 32;
            } else if (auto e = ents.find(name); e != ents.end()) {
                cp = e->second;
            }
            if (cp) {
                hit = true;
                k = end + 1;
                if (cp < 0x80) {
                    o += static_cast<char>(cp);
                } else {
                    o += static_cast<char>(0xc0 | cp >> 6);
                    o += static_cast<char>(0x80 | (cp & 0x3f));
                }
            }
        }
        if (!hit) o += s[k++];
    }
    f.push(in.str(o));
    return Status::Ok;
}
Status opAscii2Text(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (!v.isNumber() && !v.isNull()) return in.raise(f, "bad number");
    const double code = std::trunc(double(numOf(v)));
    const uint32_t cp = !(code > 0) ? 0 : code > 0x10ffff ? 0xfffd : static_cast<uint32_t>(code);
    std::string o;
    if (cp == 0) {
    } else if (cp < 0x80)
        o += static_cast<char>(cp);
    else if (cp < 0x800) {
        o += static_cast<char>(0xc0 | cp >> 6);
        o += static_cast<char>(0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
        o += static_cast<char>(0xe0 | cp >> 12);
        o += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
        o += static_cast<char>(0x80 | (cp & 0x3f));
    } else {
        o += static_cast<char>(0xf0 | cp >> 18);
        o += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
        o += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
        o += static_cast<char>(0x80 | (cp & 0x3f));
    }
    f.push(in.str(o));
    return Status::Ok;
}

// A `format` other than 0 is for a whole address: it keeps what an address is made of, and what is encoded already.
std::string urlEncode(std::string_view s, bool format) {
    static const char hex[] = "0123456789abcdef";
    std::string b;
    auto esc = [&](unsigned char c) {
        b += '%';
        b += hex[c >> 4];
        b += hex[c & 15];
    };
    for (size_t k = 0; k < s.size(); ++k) {
        unsigned char c = static_cast<unsigned char>(s[k]);
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.')
            b += static_cast<char>(c);
        else if (format && (c == '~' || std::strchr("!*,;:@&=+/?", c)))
            b += static_cast<char>(c);
        else if (format && c == '%' && k + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[k + 1])) &&
                 std::isxdigit(static_cast<unsigned char>(s[k + 2])))
            b += '%';
        else if (c == ' ' && !format)
            b += '+';
        else {
            if (c == '\n' && !format) esc('\r');
            esc(c);
        }
    }
    return b;
}
// An encoded newline after an encoded return is dropped; in a parameter (`param`) it takes the place of one just before it.
std::string urlDecode(std::string_view s, bool param = false) {
    std::string b;
    bool prevCR = false;
    auto hv = [](char c) {
        return std::isdigit(static_cast<unsigned char>(c))    ? c - '0'
               : std::isxdigit(static_cast<unsigned char>(c)) ? (std::tolower(c) - 'a' + 10)
                                                              : -1;
    };
    for (size_t k = 0; k < s.size(); ++k) {
        if (s[k] == '%' && k + 2 < s.size() && hv(s[k + 1]) >= 0 && hv(s[k + 2]) >= 0) {
            int n = hv(s[k + 1]) * 16 + hv(s[k + 2]);
            if (n != 0) {
                if (param && n == '\n' && !b.empty() && b.back() == '\r') b.pop_back();
                if (param || !(n == '\n' && prevCR)) b += static_cast<char>(n);
                prevCR = n == '\r';
                k += 2;
                continue;
            }
        }
        b += s[k] == '+' ? ' ' : s[k];
    }
    size_t k = 0;  // what is not UTF-8 is read as Latin-1
    for (Rune r; k < b.size() && ((r = runeAt(b, k)).cp < 0x110000 || r.cp == 0x1100ff);) k += r.len;
    if (k == b.size()) return b;
    std::string u;
    for (const char c : b) {
        const unsigned char x = static_cast<unsigned char>(c);
        if (x >= 0x80) u += static_cast<char>(0xc0 | x >> 6);
        u += static_cast<char>(x >= 0x80 ? 0x80 | (x & 0x3f) : x);
    }
    return u;
}
Status opUrlEncode(Interp& in, Frame& f, const Ins&) {
    Value fmt = f.pop(), t = f.pop();
    f.push(in.str(t.isNull() ? "" : urlEncode(stripMarkers(labelOf(in, t)), numOf(fmt) != 0)));
    return Status::Ok;
}
Status opUrlDecode(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    f.push(in.str(v.isString() ? urlDecode(v.str()->view()) : ""));
    return Status::Ok;
}

}  // namespace

Value paramsToList(Interp& in, std::string_view text) {
    Value r = makeList(in);
    if (!text.empty()) {
        std::string s(text);
        size_t p = 0;
        while (p <= s.size()) {
            size_t e = s.find_first_of("&;", p);
            if (e == std::string::npos) e = s.size();
            std::string pair = s.substr(p, e - p);
            p = e + 1;
            if (pair.empty()) continue;
            size_t eq = pair.find('=');
            Value key = in.str(urlDecode(eq == std::string::npos ? pair : pair.substr(0, eq), true));
            Value val = in.str(eq == std::string::npos ? "" : urlDecode(pair.substr(eq + 1), true));
            List* l = r.list();
            if (l->assocHas(key)) {  // a repeated key collects its values into a list
                Value prev = l->assocGet(key);
                if (prev.isList())
                    prev.list()->append(val);
                else {
                    Value pl = makeList(in);
                    pl.list()->append(prev);
                    pl.list()->append(val);
                    l->assocSet(key, pl);
                }
                continue;
            }
            l->append(key);
            l->assocSet(key, val);
        }
    }
    return r;
}

namespace {

Status opParams2List(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    f.push(paramsToList(in, v.isString() ? v.str()->view() : std::string_view()));
    return Status::Ok;
}
Status opList2Params(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    auto enc = [&](const Value& x, bool value = false) {
        if (value && ((x.isHeap() && !x.isString()) || x.tag() == Tag::World || in.prog.isResource(x))) {
            char buf[32];  // an object as a value is its reference
            std::snprintf(buf, sizeof buf, "[0x%x]", in.refWordOf(x));
            return urlEncode(buf, false);
        }
        return urlEncode(stripMarkers(labelOf(in, x)), false);
    };
    std::string out;
    if (v.isList()) {
        const List* l = v.list();
        bool first = true;
        for (const Value& e : *l) {
            if (!first) out += '&';
            first = false;
            if (l->hasAssoc() && l->assocHas(e)) {
                Value x = l->assocGet(e);
                if (x.isList()) {  // a list value repeats the key
                    bool firstv = true;
                    for (const Value& el : *x.list()) {
                        if (!firstv) out += '&';
                        firstv = false;
                        out += enc(e) + "=" + enc(el, true);
                    }
                    continue;
                }
                out += enc(e);
                if (!x.isNull()) out += "=" + enc(x, true);
                continue;
            }
            out += enc(e);
        }
    }
    f.push(in.str(out));
    return Status::Ok;
}

Status opMd5(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (!v.isString()) {  // a file hashes its contents
        if (in.isFileValue(v))
            if (Status s = in.checkDisk(f, in.filePath(v)); s != Status::Ok) return s;
        std::vector<uint8_t> data;
        if (!v.isList() && (in.isFileValue(v) || in.prog.resourceOf(v)) && fileBytesOf(in, v, data)) {
            f.push(in.str(md5Hex(std::string_view(reinterpret_cast<const char*>(data.data()), data.size()))));
            return Status::Ok;
        }
        f.push(Value());
        return Status::Ok;
    }
    f.push(in.str(md5Hex(v.str()->view())));
    return Status::Ok;
}
Status opSha1(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (!v.isString()) {
        if (in.isFileValue(v))
            if (Status s = in.checkDisk(f, in.filePath(v)); s != Status::Ok) return s;
        std::vector<uint8_t> data;
        if (!v.isList() && (in.isFileValue(v) || in.prog.resourceOf(v)) && fileBytesOf(in, v, data))
            f.push(in.str(sha1Hex(std::string_view(reinterpret_cast<const char*>(data.data()), data.size()))));
        else
            f.push(Value());
        return Status::Ok;
    }
    f.push(in.str(sha1Hex(v.str()->view())));
    return Status::Ok;
}

template <bool CI>
Status opSortText([[maybe_unused]] Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    std::vector<std::string> a(n);
    for (uint32_t k = n; k-- > 0;) {
        const Value v = f.pop();  // anything but text counts as ""
        if (v.isString()) a[k] = CI ? stripNameMacros(v.str()->view()) : std::string(v.str()->view());
    }
    bool asc = false, desc = false;
    for (size_t k = 0; k + 1 < a.size(); ++k) {
        const int c = CI ? orderFold(a[k], a[k + 1]) : a[k].compare(a[k + 1]);
        if (c < 0)
            asc = true;
        else if (c > 0)
            desc = true;
    }
    f.push(Value::number(asc == desc ? 0.0f : asc ? 1.0f : -1.0f));
    return Status::Ok;
}

// ---- characters (UTF-8 code points) ------------------------------------------------------------

std::vector<std::pair<size_t, size_t>> charSpans(const std::string& s) {
    std::vector<std::pair<size_t, size_t>> v;
    for (size_t k = 0; k < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[k]);
        size_t n = c >= 0xf8 ? 1 : c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
        n = std::min(n, s.size() - k);
        v.emplace_back(k, n);
        k += n;
    }
    return v;
}
Status opLengthChar(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    Value n;
    if (v.isString())
        f.push(Value::number(static_cast<float>(charSpans(std::string(v.str()->view())).size())));
    else if (v.isList())
        f.push(Value::number(static_cast<float>(v.list()->size())));
    else if (float c[3]; int parts = v.isHeap() ? vectorParts(in, v, c) : 0)
        f.push(Value::number(static_cast<float>(parts)));
    else if (fileLength(in, v, n))
        f.push(std::move(n));
    else
        f.push(Value::number(0));
    return Status::Ok;
}
Status opCopyTextChar(Interp& in, Frame& f, const Ins&) {
    Value e = f.pop(), s = f.pop(), t = f.pop();
    std::string str = textOf(in, t);
    auto sp = charSpans(str);
    int64_t n = static_cast<int64_t>(sp.size());
    int64_t st = s.isNumber() ? static_cast<int64_t>(s.num()) : 1,
            en = e.isNumber() ? static_cast<int64_t>(e.num()) : 0;
    textRange(st, en, n, wideText(str));
    if (st >= en || st > n) {
        f.push(in.str(""));
        return Status::Ok;
    }
    size_t b = sp[static_cast<size_t>(st - 1)].first;
    size_t eb = en - 1 < n ? sp[static_cast<size_t>(en - 1)].first : str.size();
    f.push(in.str(str.substr(b, eb - b)));
    return Status::Ok;
}
// findtext_char(H, N, Start, End): the byte search, with the answer in characters.
template <bool CI>
Status opFindTextChar(Interp& in, Frame& f, const Ins&) {
    Value e = f.pop(), s = f.pop(), nd = f.pop(), h = f.pop();
    if (isRegexValue(in, nd)) {
        Value r;
        int64_t from = regexStartArg(s), to = regexEndArg(e);
        if (from > 0 && to > 1 && to < from && h.isString() && wideText(h.str()->view())) to = 0;
        Status st = regexFindText(in, f, h, nd, from, to, true, r);
        if (st == Status::Ok) f.push(r);
        return st;
    }
    const std::string hay(h.isString() ? h.str()->view() : std::string_view()),
        needle(nd.isString() ? nd.str()->view() : std::string_view());
    auto sp = charSpans(hay);
    int64_t n = static_cast<int64_t>(sp.size());
    int64_t st = regexStartArg(s), en = regexEndArg(e);
    if (st > 0 && en > 1 && en < st && wideText(hay)) en = 0;
    if (st <= 0) st = std::max<int64_t>(st + n + 1, 1);
    if (en <= 0) en += n + 1;
    en = std::min(en, n + 1);
    int64_t r = 0;
    if (needle.empty()) {
        r = st <= en ? st : 0;
    } else if (st < en && st <= n) {
        const size_t b = sp[static_cast<size_t>(st - 1)].first;
        const std::string_view upTo =
            std::string_view(hay).substr(0, en - 1 < n ? sp[static_cast<size_t>(en - 1)].first : hay.size());
        size_t len;
        const size_t at = CI ? findFold(upTo, needle, b, len) : upTo.find(needle, b);
        if (at != std::string::npos)
            r = std::upper_bound(sp.begin(), sp.end(), std::pair<size_t, size_t>(at, ~size_t(0))) - sp.begin();
    }
    f.push(Value::number(static_cast<float>(r)));
    return Status::Ok;
}
// Start is the last position a match may begin at (0 and below count from the end), End the first.
template <bool CI, bool Chars>
Status opFindLastText([[maybe_unused]] Interp& in, Frame& f, const Ins&) {
    Value e = f.pop(), s = f.pop(), nd = f.pop(), h = f.pop();
    const std::string hay(h.isString() ? h.str()->view() : std::string_view()),
        needle(nd.isString() ? nd.str()->view() : std::string_view());
    const std::vector<std::pair<size_t, size_t>> sp = Chars ? charSpans(hay) : std::vector<std::pair<size_t, size_t>>();
    const int64_t n = static_cast<int64_t>(Chars ? sp.size() : hay.size());
    int64_t st = s.isNumber() ? static_cast<int64_t>(s.num()) : 0,
            en = e.isNumber() ? static_cast<int64_t>(e.num()) : 1;
    if (Chars && wideText(hay) && en > 0 && st > 1 && st < en && en <= n + 1) st = 0;
    if (st <= 0) st = n + 1 + st;
    if (en <= 0) en = n + 1 + en;
    st = std::min(st, n + 1);
    en = std::max<int64_t>(en, 1);
    int64_t r = 0;
    if (en <= st) {
        auto byteAt = [&](int64_t p) {
            const size_t k = static_cast<size_t>(p - 1);
            return !Chars ? k : k < sp.size() ? sp[k].first : hay.size();
        };
        const size_t at = CI ? rfindFold(hay, needle, byteAt(st)) : hay.rfind(needle, byteAt(st));
        if (at != std::string::npos && at >= byteAt(en)) {
            r = static_cast<int64_t>(at) + 1;
            if (Chars) r = std::lower_bound(sp.begin(), sp.end(), std::pair<size_t, size_t>(at, 0)) - sp.begin() + 1;
        }
    }
    f.push(Value::number(static_cast<float>(r)));
    return Status::Ok;
}
// text2ascii_char(T, pos): the character at a position counted in characters. More than one past the end of text that is
// not all ASCII gives the first.
Status opText2AsciiChar(Interp& in, Frame& f, const Ins&) {
    Value p = f.pop(), t = f.pop();
    std::string s = t.isString() ? textOf(in, t) : std::string();
    auto sp = charSpans(s);
    int64_t n = static_cast<int64_t>(sp.size()), at = p.isNumber() ? static_cast<int64_t>(p.num()) : 1;
    if (at < 0) at = n + 1 + at < 1 ? n + 1 : n + 1 + at;
    if (at == 0 || (at > n + 1 && wideText(s))) at = 1;
    f.push(Value::number(at <= n ? static_cast<float>(codeAt(s, sp[static_cast<size_t>(at - 1)].first)) : 0.0f));
    return Status::Ok;
}
// A <=> B: -1, 0 or 1; text with text, numbers with numbers, null as either.
Status opCompare(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    auto numeric = [](const Value& v) { return v.isNumber() || v.isNull(); };
    auto textual = [](const Value& v) { return v.isString() || v.isNull(); };
    int c = 0;
    if (Value out; orderOperator(in, 0x17d, a, b, out)) {
        f.push(std::move(out));
        return Status::Ok;
    }
    if (numeric(a) && numeric(b)) {
        c = numOf(a) < numOf(b) ? -1 : numOf(a) > numOf(b) ? 1 : 0;
    } else if (textual(a) && textual(b)) {
        c = textOf(in, a).compare(textOf(in, b));
    } else if (!numeric(b) && !textual(b)) {
        f.push(a);  // a reference on the right gives the left operand, as `<` does
        return Status::Ok;
    } else {
        return in.raiseText(
            f, "type mismatch: cannot compare " + in.dmOperand(a) + " to " + (b.isNull() ? "0" : in.dmOperand(b)));
    }
    f.push(Value::number(c < 0 ? -1.0f : c > 0 ? 1.0f : 0.0f));
    return Status::Ok;
}
Status opText2NumRadix(Interp& in, Frame& f, const Ins&) {
    Value rd = f.pop(), v = f.pop();
    int radix = static_cast<int>(numOf(rd));
    std::string s = textOf(in, v);
    if (radix < 2 || radix > 36) return in.raise(f, "invalid radix");
    if (v.isNumber()) {
        f.push(v);
        return Status::Ok;
    }
    size_t k = 0;
    while (k < s.size() && std::isspace(static_cast<unsigned char>(s[k]))) ++k;
    bool neg = false;
    if (k < s.size() && (s[k] == '-' || s[k] == '+')) neg = s[k++] == '-';
    if ((radix == 10 || radix == 16) && k + 1 < s.size() && s[k] == '0' && (s[k + 1] == 'x' || s[k + 1] == 'X')) {
        radix = 16;
        if (k + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[k + 2]))) k += 2;
    }
    double acc = 0;
    size_t digits = 0;
    for (; k < s.size(); ++k, ++digits) {
        int c = static_cast<unsigned char>(s[k]);
        int d = std::isdigit(c) ? c - '0' : std::isalpha(c) ? std::tolower(c) - 'a' + 10 : 99;
        if (d >= radix) break;
        acc = acc * radix + d;
    }
    if (digits && k < s.size() && s[k] == '.') {
        double place = 1.0 / radix;
        for (++k; k < s.size(); ++k, place /= radix) {
            int c = static_cast<unsigned char>(s[k]);
            int d = std::isdigit(c) ? c - '0' : std::isalpha(c) ? std::tolower(c) - 'a' + 10 : 99;
            if (d >= radix) break;
            acc += d * place;
        }
    }
    if (digits && k + 1 < s.size() && (s[k] == 'e' || s[k] == 'E')) {
        char* end = nullptr;
        long ex = std::strtol(s.c_str() + k + 1, &end, 10);
        if (end != s.c_str() + k + 1) acc *= std::pow(double(radix), double(std::clamp(ex, -400l, 400l)));
    }
    f.push(digits ? Value::number(static_cast<float>(neg ? -acc : acc)) : Value());
    return Status::Ok;
}
Status opNum2TextRadix(Interp& in, Frame& f, const Ins&) {
    Value rd = f.pop(), dg = f.pop(), v = f.pop();
    const int radix = toI32(numOf(rd));
    if (radix < 2 || radix > 36) return in.raise(f, "bad radix");
    const double n = std::trunc(double(numOf(v)));
    uint32_t u = std::isnan(n) ? 0 : static_cast<uint32_t>(std::min(std::fabs(n), 4294967295.0));
    const int digits = std::clamp(toI32(numOf(dg)), -32, 32);  // a negative count is a width to fill with spaces
    std::string s;
    do {
        s += "0123456789abcdefghijklmnopqrstuvwxyz"[u % static_cast<uint32_t>(radix)];
        u /= static_cast<uint32_t>(radix);
    } while (u);
    while (static_cast<int>(s.size()) < digits) s += '0';
    const bool neg = numOf(v) < 0;
    if (neg) s += '-';
    std::reverse(s.begin(), s.end());
    while (static_cast<int>(s.size()) < neg - digits) s += ' ';
    f.push(in.str(s));
    return Status::Ok;
}
template <bool Chars>
Status opSpliceText(Interp& in, Frame& f, const Ins&) {
    Value ins = f.pop(), e = f.pop(), s = f.pop(), t = f.pop();
    std::string text = t.isString() ? std::string(t.str()->view()) : "",
                add = ins.isString() ? std::string(ins.str()->view()) : "";
    const std::vector<std::pair<size_t, size_t>> sp =
        Chars ? charSpans(text) : std::vector<std::pair<size_t, size_t>>();
    int64_t n = static_cast<int64_t>(Chars ? sp.size() : text.size());
    int64_t st = toI64(std::clamp<double>(numOf(s), -2147483648.0, 2147483647.0)),
            en = toI64(std::clamp<double>(numOf(e), -2147483648.0, 2147483647.0));
    textRange(st, en, n, Chars && wideText(text));
    if (st > en) return in.raise(f, "bad text or out of bounds");
    auto byteAt = [&](int64_t p) {
        const size_t k = static_cast<size_t>(p - 1);
        return !Chars ? k : k < sp.size() ? sp[k].first : text.size();
    };
    f.push(in.str(text.substr(0, byteAt(st)) + add + text.substr(byteAt(en))));
    return Status::Ok;
}
Status opTrimText(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    std::string_view s = v.isString() ? v.str()->view() : std::string_view();
    const auto blank = [](uint32_t c) {
        return c <= 32 || c == 0x85 || c == 0xa0 || c == 0x1680 || c == 0x180e || (c >= 0x2000 && c <= 0x200d) ||
               c == 0x2028 || c == 0x2029 || c == 0x202f || c == 0x205f || c == 0x2060 || c == 0x3000 || c == 0xfeff;
    };
    for (Rune r; !s.empty() && blank((r = runeAt(s, 0)).cp);) s.remove_prefix(r.len);
    while (!s.empty()) {
        size_t p = s.size() - 1;
        while (p && s.size() - p < 4 && (static_cast<unsigned char>(s[p]) & 0xc0) == 0x80) --p;
        const Rune r = runeAt(s, p);
        if (p + r.len != s.size() || !blank(r.cp)) break;
        s.remove_suffix(r.len);
    }
    f.push(in.str(std::string(s)));
    return Status::Ok;
}

// Start and End bound where a delimiter may stand; the text outside them stays with the first and the last piece.
template <bool Chars>
Status opSplitText(Interp& in, Frame& f, const Ins&) {
    Value inc = f.pop(), e = f.pop(), s = f.pop(), d = f.pop(), t = f.pop();
    std::string text = t.isString() ? stripNameMacros(textOf(in, t)) : std::string();
    const std::vector<std::pair<size_t, size_t>> sp =
        Chars ? charSpans(text) : std::vector<std::pair<size_t, size_t>>();
    const int64_t n = static_cast<int64_t>(Chars ? sp.size() : text.size());
    auto byteAt = [&](int64_t p) {
        const size_t k = static_cast<size_t>(p - 1);
        return !Chars ? k : k < sp.size() ? sp[k].first : text.size();
    };
    if (isRegexValue(in, d)) {
        Value r;
        int64_t from = regexStartArg(s), to = regexEndArg(e);
        if (Chars && from > 0) from = static_cast<int64_t>(byteAt(std::min(from, n + 1))) + 1;
        if (Chars && to > 0) to = static_cast<int64_t>(byteAt(std::min(to, n + 1))) + 1;
        Status st = regexSplitText(in, f, text, d, from, to, truthy(inc), r);
        if (st == Status::Ok) f.push(r);
        return st;
    }
    std::string delim = d.isString() ? textOf(in, d) : std::string();
    int64_t st = s.isNumber() ? static_cast<int64_t>(s.num())
                 : s.isNull() ? 0
                              : 1,
            en = e.isNumber() ? static_cast<int64_t>(e.num()) : 0;
    const bool incl = truthy(inc), wide = Chars && wideText(text);
    if (wide && (en > n + 1 || (st > 0 && en > 1 && en < st))) en = 0;
    const bool none = st == 0, whole = en == 0 && (none || st == n + 1);
    textRange(st, en, n, false);
    Value r = makeList(in);
    List* out = r.list();
    if (text.empty() || (!whole && (none || en <= st))) {
        f.push(std::move(r));
        return Status::Ok;
    }
    size_t from = 0;
    if (whole) {
    } else if (delim.empty()) {
        for (int64_t k = st; k < std::min(en, n); ++k) {
            const size_t to = byteAt(k + 1);
            out->append(in.str(text.substr(from, to - from)));
            if (incl) out->append(in.str(""));
            from = to;
        }
    } else {
        const size_t last = byteAt(en);  // where a match may still begin
        for (size_t at = byteAt(st); (at = text.find(delim, at)) != std::string::npos && at <= last;) {
            out->append(in.str(text.substr(from, at - from)));
            if (incl) out->append(in.str(text.substr(at, delim.size())));
            from = at += delim.size();
        }
    }
    out->append(in.str(text.substr(from)));
    f.push(std::move(r));
    return Status::Ok;
}

// ---- colour -------------------------------------------------------------------------------------

int rgbByte(const Value& v) {
    float x = numOf(v);
    if (!(x > 0)) return 0;
    return x > 255 ? 255 : static_cast<int>(x);
}
template <int N>
Status opRgb(Interp& in, Frame& f, const Ins&) {
    Value a[N];
    for (int k = N; k-- > 0;) a[k] = f.pop();
    char buf[16];
    if (N == 3)
        std::snprintf(buf, sizeof buf, "#%02x%02x%02x", rgbByte(a[0]), rgbByte(a[1]), rgbByte(a[2]));
    else
        std::snprintf(buf, sizeof buf, "#%02x%02x%02x%02x", rgbByte(a[0]), rgbByte(a[1]), rgbByte(a[2]), rgbByte(a[3]));
    f.push(in.str(buf));
    return Status::Ok;
}
// rgb(C1, C2, C3, A, space)
Status opRgb5(Interp& in, Frame& f, const Ins&) {
    Value sp = f.pop(), a = f.pop(), c3 = f.pop(), c2 = f.pop(), c1 = f.pop();
    int c[3] = {rgbByte(c1), rgbByte(c2), rgbByte(c3)};
    if (const int space = colourSpace(sp)) spaceToRgb(space, numOf(c1), numOf(c2), numOf(c3), c);
    char buf[16];
    if (!a.isNumber())
        std::snprintf(buf, sizeof buf, "#%02x%02x%02x", c[0], c[1], c[2]);
    else
        std::snprintf(buf, sizeof buf, "#%02x%02x%02x%02x", c[0], c[1], c[2], rgbByte(a));
    f.push(in.str(buf));
    return Status::Ok;
}

// ---- dynamic calls ------------------------------------------------------------------------------

// The proc a call(obj, X) names: text, or a proc-path value (`/datum/proc/foo`).
const DmString* procNameOf(Interp& in, const Value& v) {
    if (v.isString()) {
        const DmString* d = in.heap.strings().find(v.str()->view());
        return d ? d : v.str();
    }
    const ProcInfo* p = v.tag() == Tag(0x26) ? in.prog.procAt(v.immediateId()) : nullptr;
    return p ? p->name : nullptr;
}

// A path names one proc, which runs with that src whatever its type is and whatever its type overrides. Text is looked
// up on the type. The caller waits for a proc named by path only when its arguments come as a list.
Status callNamed(Interp& in, Frame& f, Value recv, const Value& name, const DmString* nm, std::vector<Value>& args,
                 const Value& spread, bool listed) {
    if (in.pointed(recv)) {
        Value at;
        if (Status s = in.derefFully(f, recv, at); s != Status::Ok) return s;
        recv = std::move(at);
    }
    if (recv.isString()) return in.raise(f, "library call must use a constant library name or call_ext()");
    if (nm && !name.isString()) {
        ProcInfo* p = in.prog.procAt(name.immediateId());
        if (Status s = bindNamed(in, f, p, args, spread); s != Status::Ok) return s;
        if (!listed) return callNoWait(in, f, p, recv, args);
        in.nextByName = true;
        return begunByName(in, f, callProc(in, f, p, recv, args));
    }
    if (!nm) nm = in.str("").str();
    if (recv.isNull()) return in.raise(f, "Cannot execute null.%s().", std::string(nm->view()).c_str());
    in.nextByName = true;
    return begunByName(in, f, callMember(in, f, std::move(recv), nm, args, spread, true));
}

// call(obj, "name")(args): [recv][name][args...]
Status opCallNamed(Interp& in, Frame& f, const Ins& i) {
    std::vector<Value> args = takeArgs(f, i.a, nullptr);
    Value name = f.pop(), recv = f.pop();
    const DmString* nm = procNameOf(in, name);
    return callNamed(in, f, std::move(recv), name, nm, args, Value(), false);
}
Status opCallNamedArglist(Interp& in, Frame& f, const Ins&) {
    Value al = f.pop(), name = f.pop(), recv = f.pop();
    std::vector<Value> args;
    if (al.isList())
        for (const Value& v : *al.list()) args.push_back(v);
    const DmString* nm = procNameOf(in, name);
    return callNamed(in, f, std::move(recv), name, nm, args, al, true);
}
// call("/proc/path")(args): [name][args...]
Status opCallName(Interp& in, Frame& f, const Ins& i) {
    std::vector<Value> args = takeArgs(f, i.a, nullptr);
    Value name = f.pop();
    return callGlobal(in, f, name, args, Value());
}
Status opCallGlobalArglist(Interp& in, Frame& f, const Ins&) {
    Value al = f.pop(), name = f.pop();
    std::vector<Value> args;
    if (al.isList())
        for (const Value& v : *al.list()) args.push_back(v);
    return callGlobal(in, f, name, args, al);
}

// CRASH(msg): a survivable runtime error.
Status opCrash(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    return in.raiseText(f, in.toText(v));
}

// turn(dir, angle), and of a matrix, icon or vector.
Status opTurn(Interp& in, Frame& f, const Ins&) {
    Value ang = f.pop(), d = f.pop();
    if (d.isNumber()) {
        static const int ring[8] = {1, 5, 4, 6, 2, 10, 8, 9};  // N NE E SE S SW W NW
        int dir = static_cast<int>(d.num());
        int idx = -1;
        for (int k = 0; k < 8; ++k)
            if (ring[k] == dir) idx = k;
        // Positive turns counter-clockwise; the angle is cut toward zero to a multiple of 45.
        int steps = -static_cast<int>(std::trunc(std::fmod(double(numOf(ang)), 360.0) / 45.0));
        if (idx < 0) {  // no direction turns to a random one, drawn outside rand()'s sequence
            static std::minstd_rand draw{std::random_device{}()};
            f.push(Value::number(static_cast<float>(steps ? ring[draw() % 8] : dir)));
            return Status::Ok;
        }
        f.push(Value::number(static_cast<float>(ring[((idx + steps) % 8 + 8) % 8])));
        return Status::Ok;
    }
    if (isVector(in, d)) {
        Value turned;
        if (Status st = vectorTurned(in, f, d, ang, turned); st != Status::Ok) return st;
        f.push(std::move(turned));
        return Status::Ok;
    }
    Value out;
    if (turnValue(in, f, d, numOf(ang), out)) {
        f.push(std::move(out));
        return Status::Ok;
    }
    if (!in.prog.isResource(d) && !d.isNull()) return in.raise(f, "bad turn");
    f.push(d);
    return Status::Ok;
}

// The path a string or a file() names; false for anything else.
bool pathOf(Interp& in, const Value& v, std::string& out) {
    if (v.isString())
        out = std::string(v.str()->view());
    else if (in.isFileValue(v))
        out = in.filePath(v);
    else
        return false;
    std::replace(out.begin(), out.end(), '\\', '/');
    return true;
}
// A resource ('a.txt') is not a disk path: fexists() has no answer for it and file2text() reads the compiled copy.
Status opFileExists(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    std::string p;
    if (in.prog.resourceOf(v) || in.givenName(v)) {
        f.push(Value());
        return Status::Ok;
    }
    if (pathOf(in, v, p))
        if (Status s = in.checkDisk(f, p); s != Status::Ok) return s;
    f.push(pathOf(in, v, p) ? boolv(fileExists(p.empty() ? "." : p)) : Value());  // "" is the working directory
    return Status::Ok;
}
// A file as text: no byte-order mark, no carriage returns, nothing past a zero byte, and a byte that is no UTF-8 as the
// character of that code. A format marker (0xff and its selector) stays.
std::string fileText(std::string s) {
    s.resize(std::min(s.size(), s.find('\0')));
    if (s.compare(0, 3, "\xef\xbb\xbf") == 0) s.erase(0, 3);
    if (std::none_of(s.begin(), s.end(), [](char c) { return c == '\r' || (c & 0x80); })) return s;
    std::string o;
    o.reserve(s.size());
    for (size_t k = 0; k < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[k]);
        size_t n = c < 0x80 ? 1 : c >= 0xf5 ? 0 : c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc2 ? 2 : 0;
        if (n > s.size() - k) n = 0;
        for (size_t j = 1; j < n; ++j)
            if ((s[k + j] & 0xc0) != 0x80) n = 0;
        if (c == kFmtMarker && (k + 1 == s.size() || !(s[k + 1] & 0x80))) n = 1;
        if (n == 0) {
            o += static_cast<char>(0xc0 | c >> 6);
            o += static_cast<char>(0x80 | (c & 0x3f));
            ++k;
            continue;
        }
        if (c != '\r') o.append(s, k, n);
        k += n;
    }
    return o;
}
Status opFile2Text(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    std::string txt, p;
    if (const dmb::RscResource* r = in.prog.resourceOf(v)) {
        if (in.prog.rsc) {
            auto sp = in.prog.rsc->bytes(*r);
            f.push(in.str(fileText(std::string(reinterpret_cast<const char*>(sp.data()), sp.size()))));
        } else {
            f.push(Value());
        }
    } else if (!pathOf(in, v, p)) {
        f.push(Value());
    } else {
        if (Status s = in.checkDisk(f, p); s != Status::Ok) return s;
        const bool ok = p.empty() || readFileText(p, txt);
        f.push(ok ? in.str(fileText(std::move(txt))) : Value());
    }
    return Status::Ok;
}
// ftime(File, IsCreation): when the file was last written, in 1/10 s since 2000. A missing one reads as (uint32)-1.
Status opFileTime(Interp& in, Frame& f, const Ins&) {
    f.pop();
    Value v = f.pop();
    std::string p;
    if (!pathOf(in, v, p)) return in.raise(f, "bad file");
    if (Status s = in.checkDisk(f, p); s != Status::Ok) return s;
    struct stat st{};
    const double t = ::stat(p.c_str(), &st) == 0 ? double(st.st_mtime) : 4294967295.0;
    f.push(Value::number(static_cast<float>((t - 946684800.0) * 10)));
    return Status::Ok;
}
Status opIsFile(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    bool is = in.isFileValue(v) || (in.prog.isResource(v) &&
                                    (in.copiedIcons.count(v.immediateId()) || in.prog.resourceIsFile(v.immediateId())));
    f.condFlag = is;
    f.push(boolv(is));
    return Status::Ok;
}

// ---- time2text -----------------------------------------------------------------------------------

std::string formatDmTime(const struct tm& t, std::string_view fmt) {
    static const char* months[] = {"January", "February", "March",     "April",   "May",      "June",
                                   "July",    "August",   "September", "October", "November", "December"};
    static const char* days[] = {"Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"};
    static const char* toks[] = {"Month", "YYYY", "DDD", "MMM", "Day", "YY", "MM", "DD", "hh", "mm", "ss"};
    std::string o;
    char b[16];
    for (size_t i = 0; i < fmt.size();) {
        const char* hit = nullptr;
        for (const char* tk : toks)
            if (fmt.compare(i, std::strlen(tk), tk) == 0) {
                hit = tk;
                break;
            }
        if (!hit) {
            o += fmt[i++];
            continue;
        }
        std::string_view k(hit);
        i += k.size();
        if (k == "Month")
            o += months[t.tm_mon];
        else if (k == "YYYY") {
            std::snprintf(b, sizeof b, "%04d", t.tm_year + 1900);
            o += b;
        } else if (k == "YY") {
            std::snprintf(b, sizeof b, "%02d", (t.tm_year + 1900) % 100);
            o += b;
        } else if (k == "Day")
            o += days[t.tm_wday];
        else if (k == "DDD")
            o += std::string(days[t.tm_wday]).substr(0, 3);
        else if (k == "MMM")
            o += std::string(months[t.tm_mon]).substr(0, 3);
        else {
            int v = k == "MM"   ? t.tm_mon + 1
                    : k == "DD" ? t.tm_mday
                    : k == "hh" ? t.tm_hour
                    : k == "mm" ? t.tm_min
                                : t.tm_sec;
            std::snprintf(b, sizeof b, "%02d", v);
            o += b;
        }
    }
    return o;
}

// time2text(Time, Format[, TimeZone]): Time is tenths of a second since 2000-01-01 UTC, or since today's
// midnight when it is small enough to be a world.time value.
template <bool Zone>
Status opTime2Text(Interp& in, Frame& f, const Ins&) {
    Value tz = Zone ? f.pop() : Value();
    Value fmt = f.pop(), tv = f.pop();
    time_t now = std::time(nullptr);
    time_t instant;
    if (tv.isNull())
        instant = now;
    else {
        double tenths = numOf(tv);
        double secs = std::trunc(tenths / 10);
        time_t base = 946684800;  // 2000-01-01 UTC
        if (std::fabs(tenths) < 6048000) {
            struct tm g;
            gmtime_r(&now, &g);
            g.tm_hour = g.tm_min = g.tm_sec = 0;
            base = timegm(&g);
        }
        instant = base + static_cast<time_t>(secs);
    }
    struct tm t;
    if (Zone && tz.isNumber() && std::fabs(tz.num()) < 24) {
        instant += static_cast<time_t>(tz.num() * 3600.0f);
        gmtime_r(&instant, &t);
    } else {
        localtime_r(&instant, &t);
    }
    std::string f2 = fmt.isString() && fmt.str()->len() ? std::string(fmt.str()->view()) : "DDD MMM DD hh:mm:ss YYYY";
    f.push(in.str(formatDmTime(t, f2)));
    return Status::Ok;
}

// animate(target, params...): the call's arglist holds the target at an integer key (a call without one continues the
// chain of the last that had one) and each step parameter at a string key. The target's vars take their final values at
// once, then the host is told so it can show the tween to the clients that see the target.
static bool alphaAfter(const std::vector<std::pair<Value, Value>>& params, const Value& key) {
    bool seen = false;
    for (const auto& [k, v] : params) {
        if (seen && k.str()->view() == "alpha") return true;
        seen = seen || k.bits() == key.bits();
    }
    return false;
}
Status opAnimate(Interp& in, Frame& f, const Ins&) {
    constexpr int32_t kRelative = 256;
    Value args = f.pop();
    f.push(Value());
    if (!args.isList()) return Status::Ok;
    List* l = args.list();
    Value target;
    bool named = false;
    std::vector<std::pair<Value, Value>> params;
    int32_t flags = 0;
    // Arguments without a name are the target, unless the first is a number, a list or a look, and then these in order.
    static const char* const kPlaces[] = {"time", "loop", "easing", "flags"};
    size_t place = 0;
    bool first = true;
    Value byName;  // the arglist with those given their names
    for (uint32_t k = 0; k < l->size(); ++k) {
        const Value& e = l->at(k);
        if (e.isString() && l->assocHas(e)) {
            params.emplace_back(e, l->assocGet(e));
            if (e.str()->view() == "flags" && l->assocGet(e).isNumber()) flags = int32_t(l->assocGet(e).num());
        } else if (std::exchange(first, false) && !e.isNumber()) {
            target = e;
            const Datum* d = e.isHeap() && !e.isString() && !e.isList() ? e.datum() : nullptr;
            named = !e.isList() && !(d && (d->frozen() || in.prog.types[d->vmFlags]->visFamily == kVisMutable));
        } else if (place < std::size(kPlaces)) {
            const Value key = in.str(kPlaces[place++]);
            if (!e.isNumber() || l->assocHas(key)) continue;
            if (!byName.isList()) {
                byName = in.heap.newList(l->size());
                for (const Value& o : *l) {
                    byName.list()->append(o);
                    if (o.isString() && l->assocHas(o)) byName.list()->assocSet(o, l->assocGet(o));
                }
            }
            byName.list()->append(key);
            byName.list()->assocSet(key, e);
            if (place == std::size(kPlaces)) flags = int32_t(e.num());
        }
    }
    if (byName.isList()) args = byName;
    if (named && (!target.isHeap() || target.isString() || (target.tag() == Tag::Datum && !in.isFilter(target))))
        return in.raise(f, "invalid object type %d:%u", int(target.tag()),
                        target.isHeap()   ? target.ptr()->id()
                        : target.isNull() ? 0u
                                          : target.immediateId());
    if (named) {
        if (in.isFilter(target))
            if (Datum* e = in.filterEntry(target.datum())) target = Value::of(e);  // what a held one stands for
        in.animTarget = target.datum();
    } else {
        if (!in.animTarget || in.animTarget->deleted()) return Status::Ok;
        target = Value::of(in.animTarget);
    }
    static const char* const kMeta[] = {"time", "loop", "easing", "flags", "delay", "tag", "command"};
    constexpr int32_t kEndNow = 1, kParallel = 4;
    auto startsChain = [&](const Datum* wearer) {
        if (!named) return false;
        const bool goesOn = in.animWearer == wearer && in.animFocus != target.datum() && in.animTick == in.now() &&
                            !(flags & (kEndNow | kParallel));
        in.animFocus = target.datum(), in.animWearer = wearer, in.animTick = in.now();
        return !goesOn;
    };
    if (in.isFilter(target)) {  // the look of what wears it changes
        Datum* holder = in.filterHolder(target.datum());
        if (!holder && !target.datum()->vmAux) return in.raise(f, "Cannot animate abstract filter");
        for (auto& [k, v] : params) {
            const std::string_view name = k.str()->view();
            bool known = false;
            for (const char* m : kMeta) known = known || name == m;
            if (!known && (!holder || !in.filterHas(target.datum(), name)))
                return in.raise(f, "bad arg name '%s'", std::string(name).c_str());
        }
        if (!holder) return in.raise(f, "bad filter");
        const Value wearer = Value::of(holder);
        if (in.host) in.host->animateBegin(wearer);
        for (auto& [k, v] : params) {
            const std::string_view name = k.str()->view();
            bool meta = false;
            for (const char* m : kMeta) meta = meta || name == m;
            if (meta) continue;
            Value to = v;
            if ((flags & kRelative) && v.isNumber()) {
                Value now;
                if (Status s = in.filterGetVar(f, target.datum(), name, now); s != Status::Ok) return s;
                to = Value::number((now.isNumber() ? now.num() : 0.0f) + v.num());
            }
            if (Status s = in.filterSetVar(f, target.datum(), name, to); s != Status::Ok) return s;
        }
        in.dropDoubledFilters(holder);
        const bool starts = startsChain(holder);
        if (in.host) in.host->animate(args, wearer, starts);
        return Status::Ok;
    }
    static const char* const kAnimatable[] = {
        "alpha",   "color",      "dir",     "icon",           "icon_state",    "infra_luminosity", "invisibility",
        "layer",   "luminosity", "maptext", "maptext_height", "maptext_width", "maptext_x",        "maptext_y",
        "pixel_w", "pixel_x",    "pixel_y", "pixel_z",        "suffix",        "transform",        "appearance"};
    Datum* d = target.datum();
    size_t given = 0;  // the vars it changes
    if (in.atomOf(target) || target.tag() == Tag::Image)
        for (auto& [k, v] : params) {
            std::string_view name = k.str()->view();
            bool known = false;
            for (const char* m : kMeta) known = known || name == m;
            for (const char* m : kAnimatable)
                if (name == m) known = true, ++given;
            if (!known) return in.raise(f, "bad arg name '%s'", std::string(name).c_str());
        }
    if (in.host) in.host->animateBegin(target);
    for (auto& [k, v] : params) {
        std::string name(k.str()->view());
        bool meta = false;
        for (const char* m : kMeta) meta = meta || name == m;
        if (meta) continue;
        if (name == "appearance") {
            if (v.isNull()) continue;
            if (Status st = in.setField(f, target, k.str(), v); st != Status::Ok) return st;
            // With anything else to change, the dir and density of a look come along.
            if ((given > 1 || (flags & kRelative)) && v.isHeap() && isAppearanceSource(in, v))
                for (const DmString* n : {in.prog.nm.dir, in.prog.nm.density}) {
                    Value x;
                    Status st = in.getField(f, v, n, x);
                    if (st == Status::Ok) st = in.setField(f, target, n, x);
                    if (st != Status::Ok) return st;
                }
            continue;
        }
        uint16_t slot = d->type()->slotOf(k.str());
        if (slot == ObjType::kNoSlot) continue;
        Value now = d->get(slot);
        Value to = v;
        if ((flags & kRelative) && v.isNumber()) to = Value::number((now.isNumber() ? now.num() : 0.0f) + v.num());
        if (k.str() == in.prog.nm.color) {
            if (!to.isNull() && !to.isString() && !to.isList()) continue;
            if (to.isList() && alphaAfter(params, k)) continue;
        }
        if (in.storeVisual(d, k.str(), to)) d->set(slot, std::move(to));
    }
    if (in.host) in.host->animate(args, target, startsChain(d));
    return Status::Ok;
}
// animate(target) alone.
Status opAnimateStop(Interp& in, Frame& f, const Ins&) {
    Value target = f.pop();
    f.push(Value());
    if (!target.isHeap() || target.isString() || target.isList()) return Status::Ok;
    if (in.isFilter(target)) {
        if (!target.datum()->vmAux) return Status::Ok;
        Datum* entry = in.filterEntry(target.datum());
        if (!entry) return in.raise(f, "bad filter");
        in.animTarget = entry;
        Datum* holder = in.filterHolder(entry);
        target = Value::of(holder);
    } else {
        in.animTarget = target.datum();
    }
    if (in.host) in.host->animateStop(target);
    return Status::Ok;
}
// flick(state, atom): the animation plays on the clients that see the atom.
Status opFlick(Interp& in, Frame& f, const Ins&) {
    Value atom = f.pop();
    Value state = f.pop();
    if (in.host) in.host->flick(atom, state);
    return Status::Ok;
}
// filter(...) is one filter, or null when `type` names none.
Status opFilter(Interp& in, Frame& f, const Ins&) {
    Value a = f.pop();
    if (Status s = in.checkFiles(f, a); s != Status::Ok) return s;
    std::string error;
    Value fl = in.makeFilter(a.isList() ? a.list() : nullptr, error);
    if (!error.empty()) return in.raise(f, "%s", error.c_str());
    f.push(std::move(fl));
    return Status::Ok;
}

Status opRgb2Num(Interp& in, Frame& f, const Ins&) {
    Value space = f.pop(), c = f.pop();
    std::vector<float> comp;
    if (!colourNumbers(c, colourSpace(space), comp)) return in.raise(f, "bad color");
    Value l = makeList(in);
    for (float v : comp) l.list()->append(Value::number(v));
    f.push(std::move(l));
    return Status::Ok;
}

Status opShutdown(Interp& in, Frame&, const Ins&) {
    in.endWorld();
    return Status::Ok;
}

template <bool Neg>
Status opEquiv(Interp& in, Frame& f, const Ins&) {
    Value b = f.pop(), a = f.pop();
    f.condFlag = in.equivalent(a, b) != Neg;
    if (f.condFlag == Neg && a.isHeap() && !a.isString() && !a.isList()) {
        // A datum's own operator is asked only about something else, and the opposite one first.
        ProcInfo *other = in.userOperator(a, Neg ? "operator~=" : "operator~!"),
                 *own = other ? nullptr : in.userOperator(a, Neg ? "operator~!" : "operator~=");
        if (ProcInfo* p = other ? other : own) {
            in.callFromNative(p, a, {b});
            f.condFlag = truthy(b) == (other != nullptr);
        } else if (ProcInfo* c = in.userOperator(a, "operator<=>")) {
            in.callFromNative(c, a, {b});
            f.condFlag = (numOf(b) == 0) != Neg;
        }
    }
    f.push(boolv(f.condFlag));
    return Status::Ok;
}

// icon_states(Icon[, mode]): the state names of an icon, an icon file or a file name.
template <int N>
Status opIconStates(Interp& in, Frame& f, const Ins&) {
    Value v = f.sp >= unsigned(N) ? f.stack[f.sp - unsigned(N)] : Value();
    const Value mode = N > 1 ? f.stack[f.sp - 1] : Value();
    dropN(f, N);
    Value states;
    const bool isIcon = iconStatesOf(in, v, states);
    if (!isIcon && !v.isNull() && numOf(mode) < 2) return in.raise(f, "bad icon");
    f.push(isIcon || !v.isNull() ? std::move(states) : Value());
    return Status::Ok;
}

}  // namespace

// A value as the text functions read it: an atom with its article.
std::string labelOf(Interp& in, const Value& v) {
    const std::string t = textOf(in, v);
    return in.isAtomValue(v) && faultArticle(in.rawName(v)) ? "the " + t : t;
}

void registerStdOps() {
    reg(0x140, opEquiv<false>, "EQUIV");
    reg(0x141, opEquiv<true>, "NEQUIV");
    reg(0xdd, opIconStates<1>, "ICON_STATES");
    reg(0x114, opIconStates<2>, "ICON_STATES2");
    reg(0x5d, opShutdown, "SHUTDOWN");
    registerJsonDecodeOps();
    registerCallExtOps();
    reg(0xc0, opTime2Text<false>, "TIME2TEXT");
    reg(0x15d, opTime2Text<true>, "TIME2TEXT3");
    reg(0x128, opAnimate, "ANIMATE");
    reg(0x129, opAnimateStop, "ANIMATE1");
    reg(0x13b, opFilter, "FILTER");
    reg(0x162, opRgb2Num, "RGB2NUM");
    reg(0xc6, opDropNull<5>, "INPUTLIST");  // identity unproven: five operands, then the input guard
    reg(0xba, opNop, "INPUTGUARD");
    reg(0x5c, opFlick, "FLICK");
    reg(0x05, opStat, "STAT");
    reg(0xa2, opStatPanelActive, "STATPANEL");
    reg(0xa1, opStatPanel3, "STATPANEL3");
    reg(0xf5, opIsPath1, "ISPATH1");
    reg(0xf6, opIsPath2, "ISPATH2");
    reg(0x10a, opText2Path, "TEXT2PATH");
    reg(0xa7, opTypesof, "TYPESOF");
    reg(0x149, opIsMovable, "ISMOVABLE");
    reg(0xbc, opHasCall, "HASCALL");
    reg(0x148, opRef, "REF");
    reg(0xa8, opCkey, "CKEY");
    reg(0xb9, opCkeyEx, "CKEYEX");
    reg(0xbe, opHtmlEncode, "HTML_ENCODE");
    reg(0xbf, opHtmlDecode, "HTML_DECODE");
    reg(0xdc, opAscii2Text, "ASCII2TEXT");
    reg(0x107, opUrlEncode, "URL_ENCODE");
    reg(0x108, opUrlDecode, "URL_DECODE");
    reg(0xb8, opParams2List, "PARAMS2LIST");
    reg(0xb7, opList2Params, "LIST2PARAMS");
    reg(0x109, opMd5, "MD5");
    reg(0x14b, opSha1, "SHA1");
    reg(0x72, opSortText<true>, "SORTTEXT");
    reg(0x73, opSortText<false>, "SORTTEXTEX");
    reg(0x14d, opLengthChar, "LENGTHCHAR");
    reg(0x14e, opCopyTextChar, "COPYTEXTCHAR");
    reg(0x14f, opFindTextChar<true>, "FINDTEXTCHAR");
    reg(0x150, opFindTextChar<false>, "FINDTEXTEXCHAR");
    reg(0x14c, opText2AsciiChar, "TEXT2ASCII_CHAR");
    reg(0x132, opFindLastText<true, false>, "FINDLASTTEXT");
    reg(0x133, opFindLastText<false, false>, "FINDLASTTEXTEX");
    reg(0x153, opFindLastText<true, true>, "FINDLASTTEXT_CHAR");
    reg(0x154, opFindLastText<false, true>, "FINDLASTTEXTEX_CHAR");
    reg(0x158, opText2NumRadix, "TEXT2NUMR");
    reg(0x159, opNum2TextRadix, "NUM2TEXT3");
    reg(0x15f, opSpliceText<false>, "SPLICETEXT");
    reg(0x160, opSpliceText<true>, "SPLICETEXT_CHAR");
    reg(0x16e, opTrimText, "TRIMTEXT");
    reg(0x136, opSplitText<false>, "SPLITTEXT");
    reg(0x157, opSplitText<true>, "SPLITTEXT_CHAR");
    reg(0x17d, opCompare, "COMPARE");
    reg(0x16f, opFileTime, "FTIME");
    reg(0xbb, opRgb<3>, "RGB3");
    reg(0x113, opRgb<4>, "RGB4");
    reg(0x161, opRgb5, "RGB5");
    reg(0xb5, opCallNamed, "CALLNAMED");
    reg(0xcc, opCallNamedArglist, "CALLNAMEDARGLIST");
    reg(0x2b, opCallName, "CALLNAME");
    reg(0xcb, opCallGlobalArglist, "CALLARGLIST");
    reg(0xc7, opCrash, "CRASH");
    reg(0x6b, opTurn, "TURN");
    reg(0xf7, opFileExists, "FEXISTS");
    reg(0x9a, opFile2Text, "FILE2TEXT");
    reg(0xe4, opIsFile, "ISFILE");
}

}  // namespace within::vm

namespace within::vm {
int Interp::statOpen(const std::string& name) {
    for (size_t i = 0; i < stat.panels.size(); i++)
        if (stat.panels[i].name == name) return int(i);
    stat.panels.push_back({name, {}});
    return int(stat.panels.size()) - 1;
}
bool Interp::statActive(int idx) const {
    if (stat.selected.empty()) return idx == 0;
    return stat.panels[size_t(idx)].name == stat.selected;
}
}  // namespace within::vm
