// Text builtins.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "opcodes.h"
#include "ops.h"
#include "text.h"

namespace within::vm {

namespace {

std::string textArg(Interp& in, const Value& v) { return v.isNull() ? std::string() : in.toText(v); }

std::string copytext(const std::string& s, int64_t start, int64_t end) {
    int64_t n = static_cast<int64_t>(s.size());
    if (start == 0) return "";
    if (start < 0) start = n + 1 + start;
    if (start < 1) start = 1;
    if (end <= 0) end = n + 1 + end;
    if (end > n + 1) end = n + 1;
    if (start >= end || start > n) return "";
    return s.substr(static_cast<size_t>(start - 1), static_cast<size_t>(end - start));
}

int64_t findText(std::string_view hay, std::string_view nd, int64_t start, int64_t end, bool ci) {
    int64_t n = static_cast<int64_t>(hay.size());
    if (start <= 0) start = n + 1 + start;
    if (start < 1) start = 1;
    if (end <= 0) end = n + 1 + end;
    if (end > n + 1) end = n + 1;
    if (nd.empty() && start <= end) return start;
    if (start >= end || start > n) return 0;
    const std::string_view h = hay.substr(static_cast<size_t>(start - 1), static_cast<size_t>(end - start));
    size_t len;
    const size_t at = ci ? findFold(h, nd, 0, len) : h.find(nd);
    return at == std::string_view::npos ? 0 : start + static_cast<int64_t>(at);
}

int64_t startArg(const Value& v) { return v.isNumber() ? static_cast<int64_t>(v.num()) : v.isNull() ? 0 : 1; }
int64_t endArg(const Value& v) { return v.isNumber() ? static_cast<int64_t>(v.num()) : 0; }

Status opLength(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    Value n;
    if (v.isList())
        n = Value::number(static_cast<float>(v.list()->size()));
    else if (v.isString())
        n = Value::number(static_cast<float>(v.str()->len()));
    else if (float c[3]; int parts = v.isHeap() ? vectorParts(in, v, c) : 0)
        n = Value::number(static_cast<float>(parts));
    else if (!fileLength(in, v, n))
        n = Value::number(0);
    f.push(std::move(n));
    return Status::Ok;
}

Status opCopyText(Interp& in, Frame& f, const Ins&) {
    Value e = f.pop(), s = f.pop(), t = f.pop();
    f.push(in.str(copytext(textArg(in, t), toI64(numOf(s)), toI64(numOf(e)))));
    return Status::Ok;
}

template <bool CI>
Status opFindText(Interp& in, Frame& f, const Ins&) {
    Value e = f.pop(), s = f.pop(), nd = f.pop(), h = f.pop();
    if (isRegexValue(in, nd)) {
        Value r;
        Status st = regexFindText(in, f, h, nd, regexStartArg(s), regexEndArg(e), false, r);
        if (st == Status::Ok) f.push(r);
        return st;
    }
    f.push(Value::number(static_cast<float>(findText(h.isString() ? h.str()->view() : std::string_view(),
                                                     nd.isString() ? nd.str()->view() : std::string_view(), startArg(s),
                                                     endArg(e), CI))));
    return Status::Ok;
}

Status opUpper(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    f.push(v.isString() ? in.str(upperText(textArg(in, v))) : v);
    return Status::Ok;
}
Status opLower(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    f.push(v.isString() ? in.str(lowerText(textArg(in, v))) : v);
    return Status::Ok;
}

Status opText2Num(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    if (v.isNumber()) {
        f.push(v);
        return Status::Ok;
    }
    std::string s = textArg(in, v);
    const char* p = s.c_str();
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == '\f' || *p == '\v') ++p;
    char* end = nullptr;
    double d = std::strtod(p, &end);
    if (end == p || !std::isfinite(d))
        f.push(Value());
    else
        f.push(Value::number(static_cast<float>(d)));
    return Status::Ok;
}

Status opNum2Text1(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    f.push(in.str(formatDigits(numOf(v), 6)));
    return Status::Ok;
}

Status opNum2Text2(Interp& in, Frame& f, const Ins&) {
    Value sig = f.pop();
    Value v = f.pop();
    f.push(in.str(formatDigits(numOf(v), static_cast<int>(std::clamp(numOf(sig), 1.0f, 1000.0f)))));
    return Status::Ok;
}

Status opAddText(Interp& in, Frame& f, const Ins& i) {
    uint32_t n = std::min(i.a, f.sp);
    std::vector<Value> a(n);
    for (uint32_t k = n; k-- > 0;) a[k] = f.pop();
    std::string s;
    for (const Value& v : a)
        if (v.isString()) s += v.str()->view();
    f.push(in.str(s));
    return Status::Ok;
}

Status opText2Ascii(Interp& in, Frame& f, const Ins&) {
    Value p = f.pop();
    Value t = f.pop();
    std::string s = t.isString() ? textArg(in, t) : std::string();
    int64_t pos = p.isNumber() ? static_cast<int64_t>(p.num()) : 1;
    int64_t n = static_cast<int64_t>(s.size());
    if (pos == 0) pos = 1;
    if (pos < 0) pos = n + 1 + pos;
    if (pos < 1 || pos > n) {
        f.push(Value::number(0));
        return Status::Ok;
    }
    f.push(Value::number(static_cast<float>(codeAt(s, static_cast<size_t>(pos - 1)))));
    return Status::Ok;
}

Status opJoinText(Interp& in, Frame& f, const Ins&) {
    Value e = f.pop(), s = f.pop(), g = f.pop(), l = f.pop();
    if (!l.isList()) {
        if (!l.isString()) return in.raise(f, "bad text or out of bounds");
        f.push(l);
        return Status::Ok;
    }
    std::string glue = g.isString() ? std::string(g.str()->view()) : "";
    int64_t st = s.isNumber() ? static_cast<int64_t>(s.num()) : 1;
    int64_t en = e.isNumber() ? static_cast<int64_t>(e.num()) : 0;
    int64_t len = l.list()->size();
    if (st == 0) st = en = len + 1;  // Start 0 is an empty range
    if (st < 0) st = std::max<int64_t>(1, len + 1 + st);
    if (en <= 0) en = len + 1 + en;
    en = std::min(en, len + 1);
    std::string out;
    bool first = true;
    for (int64_t k = st; k < en && k <= len; ++k) {
        if (!first) out += glue;
        first = false;
        out += in.toText(l.list()->at(static_cast<uint32_t>(k - 1)));
    }
    f.push(in.str(out));
    return Status::Ok;
}

// The byte offset of the 1-based character `ch` of a UTF-8 string (one past the end for the position after the last).
int64_t byteOfChar(const std::string& s, int64_t ch) {
    int64_t at = 0, seen = 1;
    while (seen < ch && at < static_cast<int64_t>(s.size())) {
        unsigned char c = static_cast<unsigned char>(s[static_cast<size_t>(at)]);
        at += c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
        ++seen;
    }
    return std::min<int64_t>(at, static_cast<int64_t>(s.size())) + 1;
}

int64_t charCount(const std::string& s) {
    int64_t n = 0;
    for (size_t at = 0; at < s.size(); ++n) {
        unsigned char c = static_cast<unsigned char>(s[at]);
        at += c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
    }
    return n;
}

// CI: case-insensitive. Char: start and end count characters, not bytes.
template <bool CI, bool Char = false>
Status opReplaceText(Interp& in, Frame& f, const Ins&) {
    Value e = f.pop(), s = f.pop(), r = f.pop(), nd = f.pop(), h = f.pop();
    if (isRegexValue(in, nd)) {
        Value res;
        Status st = regexReplaceText(in, f, h, nd, r, regexStartArg(s), regexEndArg(e), Char, res);
        if (st == Status::Ok) f.push(res);
        return st;
    }
    if (!h.isString()) {  // only text is searched; a number or null gives null
        f.push(Value());
        return Status::Ok;
    }
    const std::string hay(h.str()->view()), needle(nd.isString() ? nd.str()->view() : std::string_view());
    ProcInfo* const proc = procNamed(in, r);
    const std::string repl = proc ? std::string() : textArg(in, r);
    int64_t n = static_cast<int64_t>(hay.size()), st = startArg(s), en = endArg(e);
    if (const bool wide = Char && wideText(hay); wide) {
        textRange(st, en, charCount(hay), true);
        st = byteOfChar(hay, st), en = byteOfChar(hay, en);
    } else {
        textRange(st, en, n, false);
    }
    size_t pos = 0;
    std::string out;
    auto put = [&](size_t at, size_t len) {
        out.append(hay, pos, at - pos);
        pos = at + len;
        if (proc) {
            const Value v = in.callFromNative(proc, Value(), {in.str(std::string_view(hay).substr(at, len))}, f.usr);
            if (!v.isNull()) out += in.toText(v);
        } else {
            out += CI && !needle.empty() ? likeCase(hay, at, repl, needle) : repl;
        }
    };
    if (needle.empty()) {  // the replacement goes before each character but the first
        for (size_t at = static_cast<size_t>(st - 1); at < hay.size() && at < static_cast<size_t>(en);
             at += runeAt(hay, at).len)
            if (at) put(at, 0);
    } else if (st < en) {
        const std::string_view upTo = std::string_view(hay).substr(0, static_cast<size_t>(en - 1));
        size_t len = needle.size();
        FoldFinder fold(CI ? upTo : std::string_view(), needle);
        for (size_t at = static_cast<size_t>(st - 1);;) {
            at = CI ? fold.next(at, len) : upTo.find(needle, at);
            if (at == std::string_view::npos) break;
            put(at, len);
            at += len;
        }
    }
    out.append(hay, pos, std::string::npos);
    f.push(in.str(out));
    return Status::Ok;
}

Status opIsText(Interp&, Frame& f, const Ins&) {
    Value v = f.pop();
    f.condFlag = v.isString();
    f.push(boolv(f.condFlag));
    return Status::Ok;
}
Status opIsNum(Interp&, Frame& f, const Ins&) {
    Value v = f.pop();
    f.condFlag = v.isNumber();
    f.push(boolv(f.condFlag));
    return Status::Ok;
}

// spantext / nonspantext (_char): the length of the run, from 1-based Start, of characters that are in (or are not in)
// the set. Start 0, past the text or not a number counts nothing; a negative Start counts from the end, at most back to
// 1. Case-sensitive. Membership is by character, and a stray continuation byte is a character of its own. The plain
// forms count bytes. The _char forms find Start in characters but, count the characters among the FIRST n bytes of the
// text for a run of n bytes, whatever Start is.
template <bool Span, bool Chars>
Status opSpanText(Interp&, Frame& f, const Ins&) {
    Value st = f.pop(), set = f.pop(), hay = f.pop();
    std::string h = hay.isString() ? std::string(hay.str()->view()) : std::string(),
                m = set.isString() ? std::string(set.str()->view()) : std::string();  // other values read as empty
    std::vector<uint32_t> members;
    for (size_t p = 0; p < m.size();) {
        Rune u = runeAt(m, p);
        members.push_back(u.cp);
        p += u.len;
    }
    int64_t start = st.isNumber() ? static_cast<int64_t>(st.num()) : 0;
    int64_t n = static_cast<int64_t>(h.size());
    size_t from = 0;
    bool ok = start != 0;
    if (ok && Chars) {
        std::vector<size_t> at;
        for (size_t p = 0; p < h.size(); p += runeAt(h, p).len) at.push_back(p);
        n = static_cast<int64_t>(at.size());
        if (start < 0) start = std::max<int64_t>(1, start + n + 1);
        ok = start <= n;
        if (ok) from = at[static_cast<size_t>(start - 1)];
    } else if (ok) {
        if (start < 0) start = std::max<int64_t>(1, start + n + 1);
        ok = start <= n;
        from = static_cast<size_t>(start - 1);
    }
    size_t bytes = 0;
    for (size_t p = ok ? from : h.size(); p < h.size();) {
        Rune u = runeAt(h, p);
        bool member = std::find(members.begin(), members.end(), u.cp) != members.end();
        if (member != Span) break;
        bytes += u.len;
        p += u.len;
    }
    int64_t count = static_cast<int64_t>(bytes);
    if (Chars) {
        count = 0;
        for (size_t i = 0; i < bytes; ++i) count += (static_cast<unsigned char>(h[i]) & 0xc0) != 0x80;
    }
    f.push(Value::number(static_cast<float>(count)));
    return Status::Ok;
}

}  // namespace

// The character that starts at the byte; a byte that starts none is U+FFFD.
uint32_t codeAt(const std::string& s, size_t at) {
    auto byte = [&](size_t k) { return k < s.size() ? static_cast<unsigned char>(s[k]) : 0u; };
    const uint32_t c = byte(at);
    uint32_t cp = c;
    if (c >= 0x80) {
        const size_t len = c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
        cp = len ? c & (0xffu >> (len + 1)) : 0xfffd;
        for (size_t k = 1; k < len; ++k) {
            if ((byte(at + k) & 0xc0u) != 0x80u) {
                cp = 0xfffd;
                break;
            }
            cp = (cp << 6) | (byte(at + k) & 0x3fu);
        }
    }
    return cp;
}

void registerTextOps() {
    reg(OP_LENGTH, opLength, "LENGTH");
    reg(0x6e, opCopyText, "COPYTEXT");
    reg(0x6f, opFindText<true>, "FINDTEXT");
    reg(0x70, opFindText<false>, "FINDTEXTEX");
    reg(0x74, opUpper, "UPPERTEXT");
    reg(0x75, opLower, "LOWERTEXT");
    reg(0x76, opText2Num, "TEXT2NUM");
    reg(0x77, opNum2Text1, "NUM2TEXT");
    reg(0x56, opNum2Text2, "NUM2TEXT2");
    reg(0x6c, opAddText, "ADDTEXT");
    reg(0xdb, opText2Ascii, "TEXT2ASCII");
    reg(0x137, opJoinText, "JOINTEXT");
    reg(0x130, opReplaceText<true>, "REPLACETEXT");
    reg(0x131, opReplaceText<false>, "REPLACETEXTEX");
    reg(0x151, opReplaceText<true, true>, "REPLACETEXT_CHAR");
    reg(0x152, opReplaceText<false, true>, "REPLACETEXTEX_CHAR");
    reg(0x134, opSpanText<true, false>, "SPANTEXT");
    reg(0x135, opSpanText<false, false>, "NONSPANTEXT");
    reg(0x155, opSpanText<true, true>, "SPANTEXT_CHAR");
    reg(0x156, opSpanText<false, true>, "NONSPANTEXT_CHAR");
    reg(0xa0, opIsText, "ISTEXT");
    reg(0x9f, opIsNum, "ISNUM");
}

}  // namespace within::vm
