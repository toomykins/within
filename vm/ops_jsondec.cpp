// json_decode(Text). An object is an association list, true and false are
// 1 and 0, an empty object is an empty list, and an error is the runtime error "json_decode error: ...".
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "ops.h"

namespace within::vm {

namespace {

struct JsonParser {
    Interp& in;
    std::string_view s;
    size_t pos = 0;
    std::string err;
    bool comments = true, strict = false;  // JSON_ALLOW_COMMENTS (the default), JSON_STRICT
    int depth = 0;                         // nesting is bounded so a hostile document cannot exhaust the C stack

    Value fail(const char* what) {
        err = std::string(what) + " at " + std::string(s.substr(std::min(pos, s.size()))) + " (character " +
              std::to_string(pos + 1) + ")";
        return Value();
    }
    void ws() {
        for (;;) {
            while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t' || s[pos] == '\n' || s[pos] == '\r')) ++pos;
            if (!comments || pos + 1 >= s.size() || s[pos] != '/') return;
            if (s[pos + 1] == '/') {
                pos = std::min(s.find('\n', pos), s.size());
            } else if (s[pos + 1] == '*') {
                const size_t end = s.find("*/", pos + 2);
                pos = end == std::string_view::npos ? s.size() : end + 2;
            } else {
                return;
            }
        }
    }
    Value value() {
        if (pos >= s.size()) return fail("Unexpected character");
        char c = s[pos];
        if (c == '{') return object();
        if (c == '[') return array();
        if (c == '"' || (c == '\'' && !strict)) return string();
        if (c == '-' || (c >= '0' && c <= '9')) return number();
        // A word is known by how it starts: "tru" is as good as "true".
        static const std::pair<std::string_view, Value> words[] = {
            {"true", Value::number(1)},
            {"false", Value::number(0)},
            {"null", Value()},
            {"NaN", Value::number(std::numeric_limits<float>::quiet_NaN())},
            {"Infinity", Value::number(std::numeric_limits<float>::infinity())}};
        size_t end = pos;
        while (end < s.size() && std::isalpha(static_cast<unsigned char>(s[end]))) ++end;
        const std::string_view word = s.substr(pos, end - pos);
        for (const auto& [w, v] : words)
            if (!word.empty() && w.starts_with(word) && !(strict && v.isNumber() && !std::isfinite(v.num()))) {
                pos = end;
                return v;
            }
        return fail(strict && (s[pos] == '/' || s[pos] == '\'') ? "Unexpected character"
                    : word.empty()                              ? "Expected value"
                                                                : "Unknown value");
    }
    Value object() {
        if (++depth > 512) return fail("Unexpected character");
        struct Leave {
            int& d;
            ~Leave() { --d; }
        } leave{depth};
        ++pos;
        Value l = makeList(in);
        ws();
        if (pos < s.size() && s[pos] == '}') {
            ++pos;
            return l;
        }
        for (;;) {
            ws();
            if (pos >= s.size()) return fail("Unterminated object literal");
            if (s[pos] == '}') return fail("Expected key");
            if (strict && s[pos] != '"') return fail("Unexpected character");
            Value key = s[pos] == '"' || s[pos] == '\'' ? string() : bareKey();
            if (!err.empty()) return Value();
            ws();
            if (pos >= s.size() || s[pos] != ':') return fail("Expected :");
            ++pos;
            ws();
            Value v = value();
            if (!err.empty()) return Value();
            if (!l.list()->assocHas(key)) l.list()->append(key);
            l.list()->assocSet(key, v);
            ws();
            if (pos >= s.size()) return fail("Expected comma or }");
            if (s[pos] == ',') {
                ++pos;
                continue;
            }
            if (s[pos] == '}') {
                ++pos;
                return number(l);
            }
            return fail("Expected comma or }");
        }
    }
    Value bareKey() {
        const size_t start = pos;
        while (pos < s.size() && (std::isalnum(static_cast<unsigned char>(s[pos])) || s[pos] == '_')) ++pos;
        return in.str(std::string(s.substr(start, pos - start)));
    }
    // {"__number__":"NaN"}, as json_encode writes the numbers JSON has no form for; any number in text will do.
    Value number(const Value& object) {
        if (object.list()->size() != 1) return object;
        const Value& k = object.list()->at(0);
        if (!k.isString() || k.str()->view() != "__number__") return object;
        Value v = object.list()->assocGet(k);
        const std::string_view t = v.isString() ? v.str()->view() : std::string_view();
        if (!strict) {
            if (t == "NaN") return Value::number(std::numeric_limits<float>::quiet_NaN());
            if (t == "Infinity") return Value::number(std::numeric_limits<float>::infinity());
            if (t == "-Infinity") return Value::number(-std::numeric_limits<float>::infinity());
        }
        if (t.empty() || (t[0] != '-' && !std::isdigit(static_cast<unsigned char>(t[0])))) return object;
        JsonParser p{in, t, 0, {}, false, true};
        const Value n = p.number();
        return p.err.empty() && p.pos == t.size() ? n : object;
    }
    Value array() {
        if (++depth > 512) return fail("Unexpected character");
        struct Leave {
            int& d;
            ~Leave() { --d; }
        } leave{depth};
        ++pos;
        Value l = makeList(in);
        ws();
        if (pos < s.size() && s[pos] == ']') {
            ++pos;
            return l;
        }
        for (;;) {
            ws();
            if (pos >= s.size()) return fail("Unterminated array");
            Value v = value();
            if (!err.empty()) return Value();
            l.list()->append(v);
            ws();
            if (pos >= s.size()) return fail("Expected comma or ]");
            if (s[pos] == ',') {
                ++pos;
                continue;
            }
            if (s[pos] == ']') {
                ++pos;
                return l;
            }
            return fail("Expected comma or ]");
        }
    }
    static int hexv(char d) {
        if (d >= '0' && d <= '9') return d - '0';
        if (d >= 'a' && d <= 'f') return d - 'a' + 10;
        if (d >= 'A' && d <= 'F') return d - 'A' + 10;
        return -1;
    }
    static void putUtf8(std::string& b, uint32_t cp) {
        if (cp < 0x80)
            b += static_cast<char>(cp);
        else if (cp < 0x800) {
            b += static_cast<char>(0xc0 | cp >> 6);
            b += static_cast<char>(0x80 | (cp & 0x3f));
        } else if (cp < 0x10000) {
            b += static_cast<char>(0xe0 | cp >> 12);
            b += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
            b += static_cast<char>(0x80 | (cp & 0x3f));
        } else {
            b += static_cast<char>(0xf0 | cp >> 18);
            b += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
            b += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
            b += static_cast<char>(0x80 | (cp & 0x3f));
        }
    }
    // An unterminated text ends with the document; an unknown escape is the character itself.
    Value string() {
        const char quote = s[pos++];
        std::string b;
        while (pos < s.size()) {
            char c = s[pos];
            if (c == quote) {
                ++pos;
                return in.str(b);
            }
            if (c != '\\') {
                b += c;
                ++pos;
                continue;
            }
            if (++pos >= s.size()) {
                b += '\\';
                break;
            }
            switch (s[pos]) {
                case '"': b += '"'; break;
                case '\\': b += '\\'; break;
                case '/': b += '/'; break;
                case 'b': b += '\b'; break;
                case 'f': b += '\f'; break;
                case 'n': b += '\n'; break;
                case 'r': b += '\r'; break;
                case 't': b += '\t'; break;
                case 'x':
                    if (pos + 2 >= s.size() || hexv(s[pos + 1]) < 0 || hexv(s[pos + 2]) < 0) {
                        b += 'x';
                        break;
                    }
                    putUtf8(b, static_cast<uint32_t>(hexv(s[pos + 1]) << 4 | hexv(s[pos + 2])));
                    pos += 2;
                    break;
                case 'u': {
                    uint32_t r = 0;
                    size_t k = 1;
                    for (; k <= 4 && pos + k < s.size() && hexv(s[pos + k]) >= 0; ++k)
                        r = r << 4 | static_cast<uint32_t>(hexv(s[pos + k]));
                    if (k <= 4) {
                        b += "\\u";
                        break;
                    }
                    pos += 4;
                    if (r >= 0xd800 && r <= 0xdbff && pos + 6 < s.size() && s[pos + 1] == '\\' && s[pos + 2] == 'u') {
                        uint32_t lo = 0;
                        bool ok = true;
                        for (size_t q = 3; q <= 6; ++q) {
                            int h = hexv(s[pos + q]);
                            if (h < 0) {
                                ok = false;
                                break;
                            }
                            lo = lo << 4 | static_cast<uint32_t>(h);
                        }
                        if (ok && lo >= 0xdc00 && lo <= 0xdfff) {
                            r = 0x10000 + ((r - 0xd800) << 10) + (lo - 0xdc00);
                            pos += 6;
                        }
                    }
                    if (r) putUtf8(b, r);
                    break;
                }
                default: b += s[pos];
            }
            ++pos;
        }
        return in.str(b);
    }
    Value number() {
        size_t start = pos;
        if (s[pos] == '-') ++pos;
        if (!strict && s.substr(pos).starts_with("Infinity")) {
            pos += 8;
            return Value::number(-std::numeric_limits<float>::infinity());
        }
        const bool zero = pos + 1 < s.size() && s[pos] == '0' && std::isdigit(static_cast<unsigned char>(s[pos + 1]));
        while (pos < s.size() && (std::isdigit(static_cast<unsigned char>(s[pos])) || std::strchr(".eE+-", s[pos])))
            ++pos;
        std::string t(s.substr(start, pos - start));
        char* end = nullptr;
        double d = std::strtod(t.c_str(), &end);
        if (zero || end == t.c_str()) {
            pos = start;
            return fail("Bad number");
        }
        pos = start + static_cast<size_t>(end - t.c_str());
        return Value::number(static_cast<float>(d));
    }
};

// Text after the value makes the result null, without an error.
template <bool Flags>
Status opJsonDecode(Interp& in, Frame& f, const Ins&) {
    const int flags = Flags ? static_cast<int>(numOf(f.pop())) : 2;
    Value v = f.pop();
    std::string text = v.isString() ? std::string(v.str()->view()) : std::string();
    JsonParser p{in, text, 0, {}, (flags & 2) != 0, (flags & 1) != 0};
    p.ws();
    Value out = p.value();
    if (!p.err.empty()) {
        f.push(Value());
        return in.raise(f, "json_decode error: %s", p.err.c_str());
    }
    p.ws();
    if (p.strict && !p.comments && p.pos < text.size() && text[p.pos] == '/') p.fail("Unexpected character");
    if (!p.err.empty()) return in.raise(f, "json_decode error: %s", p.err.c_str());
    f.push(p.pos < text.size() ? Value() : std::move(out));
    return Status::Ok;
}

}  // namespace

void registerJsonDecodeOps() {
    reg(0x139, opJsonDecode<false>, "JSON_DECODE");
    reg(0x168, opJsonDecode<true>, "JSON_DECODE2");
}

}  // namespace within::vm
