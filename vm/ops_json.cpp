// json_encode(Value):
// an association anywhere in a list makes it an object, non-assoc elements of such a list map to null, a
// list inside itself or deeper than 20 levels is null, objects encode as their text.
#include <cmath>
#include <cstdio>

#include "ops.h"
#include "text.h"

namespace within::vm {

namespace {

constexpr int kJsonMaxDepth = 20;

// JSON_PRETTY_PRINT (flag 1): a tab per level, ": " after a key, and ", " before the line break after an element.
thread_local bool gPretty = false;
thread_local int gIndent = 0;

void newline(std::string& b) {
    b += '\n';
    b.append(static_cast<size_t>(gIndent), '\t');
}

void encodeString(std::string& b, std::string_view raw) {
    std::string s = stripNameMacros(raw);
    b += '"';
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == kFmtMarker && i + 1 < s.size()) {  // a text macro
            i += 2;
            continue;
        }
        uint32_t cp = c;
        size_t n = 1;
        auto cont = [&](size_t k) { return i + k < s.size() && (static_cast<unsigned char>(s[i + k]) & 0xc0) == 0x80; };
        auto at = [&](size_t k) { return static_cast<unsigned char>(s[i + k]); };
        // A byte that does not start a well-formed sequence is the character with that code.
        if (c >= 0xf0 && c <= 0xf4 && cont(1) && cont(2) && cont(3) && (c != 0xf0 || at(1) >= 0x90) &&
            (c != 0xf4 || at(1) < 0x90)) {
            cp = (c & 7u) << 18 | (s[i + 1] & 0x3fu) << 12 | (s[i + 2] & 0x3fu) << 6 | (s[i + 3] & 0x3fu);
            n = 4;
        } else if (c >= 0xe0 && c <= 0xef && cont(1) && cont(2) && (c != 0xe0 || at(1) >= 0xa0)) {
            cp = (c & 15u) << 12 | (s[i + 1] & 0x3fu) << 6 | (s[i + 2] & 0x3fu);
            n = 3;
        } else if (c >= 0xc2 && c <= 0xdf && cont(1)) {
            cp = (c & 31u) << 6 | (s[i + 1] & 0x3fu);
            n = 2;
        }
        i += n;
        char tmp[16];
        switch (cp) {
            case '"': b += "\\\""; break;
            case '\\': b += "\\\\"; break;
            case '\b': b += "\\b"; break;
            case '\f': b += "\\f"; break;
            case '\n': b += "\\n"; break;
            case '\r': b += "\\r"; break;
            case '\t': b += "\\t"; break;
            default:
                if (cp < 0x20) {  // the other control characters escape into the low-surrogate range
                    std::snprintf(tmp, sizeof tmp, "\\u%04x", 0xdc00 + cp);
                    b += tmp;
                } else if (cp <= 0x7f)
                    b += static_cast<char>(cp);
                else if (cp > 0xffff) {
                    cp -= 0x10000;
                    std::snprintf(tmp, sizeof tmp, "\\u%04x\\u%04x", 0xd800 + (cp >> 10), 0xdc00 + (cp & 0x3ff));
                    b += tmp;
                } else {
                    std::snprintf(tmp, sizeof tmp, "\\u%04x", cp);
                    b += tmp;
                }
        }
    }
    b += '"';
}

void encode(Interp& in, std::string& b, const Value& v, int depth, std::vector<const List*>& path);

// An atom with a common name encodes with its article, as "[atom]" reads.
std::string objectText(Interp& in, const Value& v) {
    return (in.isAtomValue(v) && faultArticle(in.rawName(v)) ? "the " : "") + in.toText(v);
}

void encodeKey(Interp& in, std::string& b, const Value& k, int depth, std::vector<const List*>& path) {
    if (depth >= kJsonMaxDepth) {
        b += "null";
        return;
    }
    if (k.isNull())
        b += "\"\"";
    else if (k.isNumber())
        encode(in, b, k, depth, path);
    else
        encodeString(b, objectText(in, k));
}

void encodeList(Interp& in, std::string& b, const List* l, int depth, std::vector<const List*>& path) {
    for (const List* p : path)
        if (p == l ||
            (p->role() == List::kVars && l->role() == List::kVars && p->viewOwner().identical(l->viewOwner()))) {
            b += "null";
            return;
        }
    path.push_back(l);
    // The elements can change under a user operator; walk a snapshot.
    std::vector<Value> els(l->begin(), l->end());
    const bool vars = l->role() == List::kVars, obj = vars || l->role() == List::kAlist || l->hasAssoc();
    b += obj ? '{' : '[';
    if (!els.empty()) {
        if (gPretty) ++gIndent;
        if (vars)  // its own entry is left out
            std::erase_if(els, [&](const Value& e) { return e.isString() && e.str() == in.prog.nm.vars; });
        for (size_t i = 0; i < els.size(); ++i) {
            if (i) b += gPretty ? ", " : ",";
            if (gPretty) newline(b);
            if (obj) {
                encodeKey(in, b, els[i], depth + 1, path);
                b += gPretty ? ": " : ":";
                encode(in, b, vars ? in.varsEntry(l, els[i]) : l->assocGet(els[i]), depth + 1, path);
            } else {
                encode(in, b, els[i], depth + 1, path);
            }
        }
        if (gPretty) {
            --gIndent;
            newline(b);
        }
    }
    b += obj ? '}' : ']';
    path.pop_back();
}

void encode(Interp& in, std::string& b, const Value& v, int depth, std::vector<const List*>& path) {
    if (depth >= kJsonMaxDepth) {
        b += "null";
        return;
    }
    if (v.isHeap() && !v.isString() && !v.isList() && in.typeOf(v) == in.prog.ptrType && in.curTask) {
        Value at;  // a pointer encodes as what it points to
        if (in.derefLoad(*in.curTask->top, v, at) == Status::Ok) return encode(in, b, at, depth + 1, path);
    }
    if (in.isFilter(v)) {
        if (const Value p = in.filterShown(v); p.isList()) return encodeList(in, b, p.list(), depth, path);
    }
    if (int t = in.prog.matrixType; t >= 0 && v.isHeap() && !v.isString() && !v.isList() && in.typeOf(v) == t) {
        b += '[';
        for (const char* n : {"a", "b", "c", "d", "e", "f"}) {
            const DmString* key = in.heap.strings().find(n);
            const uint16_t s = key ? v.datum()->type()->slotOf(key) : ObjType::kNoSlot;
            if (*n != 'a') b += gPretty ? ", " : ",";
            encode(in, b, s == ObjType::kNoSlot ? Value() : v.datum()->peek(s), depth + 1, path);
        }
        b += ']';
        return;
    }
    if (v.isNull())
        b += "null";
    else if (v.isNumber())
        b += std::isfinite(v.num())  ? formatNum(v.num())
             : std::isnan(v.num())   ? "{\"__number__\":\"NaN\"}"
             : std::signbit(v.num()) ? "{\"__number__\":\"-Infinity\"}"
                                     : "{\"__number__\":\"Infinity\"}";
    else if (v.isString())
        encodeString(b, v.str()->view());
    else if (v.isList())
        encodeList(in, b, v.list(), depth, path);
    else
        encodeString(b, objectText(in, v));
}

Status opJsonEncode(Interp& in, Frame& f, const Ins&) {
    Value v = f.pop();
    std::string out;
    std::vector<const List*> path;
    encode(in, out, v, 0, path);
    f.push(in.str(out));
    return Status::Ok;
}

// json_encode(value, flags): the flags are a bit set, of which only JSON_PRETTY_PRINT (1) changes the text.
Status opJsonEncodeFlags(Interp& in, Frame& f, const Ins&) {
    Value flags = f.pop(), v = f.pop();
    std::string out;
    std::vector<const List*> path;
    gPretty = flags.isNumber() && (static_cast<int64_t>(flags.num()) & 1);
    gIndent = 0;
    encode(in, out, v, 0, path);
    gPretty = false;
    f.push(in.str(out));
    return Status::Ok;
}

}  // namespace

void registerJsonOps() {
    reg(0x138, opJsonEncode, "JSON_ENCODE");
    reg(0x167, opJsonEncodeFlags, "JSON_ENCODE_FLAGS");
}

}  // namespace within::vm
