// See dmregex.h.
#include "dmregex.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstring>
#include <vector>

#include <pthread.h>

#include <type_traits>

#include "bigstack.h"
#include "text.h"

namespace within::vm::dmre {

namespace {

// The letters past ASCII that are ASCII in the other case stay what they are here.
uint32_t foldRune(uint32_t c) {
    const uint32_t l = lowerRune(c);
    return l < 0x80 && c >= 0x80 ? c : l;
}

constexpr int kInf = -1;
constexpr int kCountCap = 255;
constexpr int kMaxSize = 32767;
constexpr int kMaxDepth = 5000;

struct ParseError {
    std::string msg;
};

// Runs f where the recursion it is about to do has room: on the big stack when the build has one, else on a thread
// made with the stack asked for (sanitizer builds, whose frames are also several times larger). f must not throw.
template <class F>
void deepStack(size_t bytes, F&& f) {
    if (withStackFor(bytes, f)) return;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, std::min<size_t>(std::max<size_t>(bytes * 8, size_t(64) << 20), size_t(1) << 30));
    pthread_t t;
    auto entry = [](void* p) -> void* {
        (*static_cast<std::remove_reference_t<F>*>(p))();
        return nullptr;
    };
    if (pthread_create(&t, &attr, entry, &f) == 0)
        pthread_join(t, nullptr);
    else
        f();
    pthread_attr_destroy(&attr);
}

// ---- characters ------------------------------------------------------------------------------------

// Strict UTF-8 decoding: anything else is one U+FFFD byte wide.
inline int decodeAt(const unsigned char* s, size_t n, size_t i, uint32_t& r) {
    unsigned char b = s[i];
    if (b < 0x80) {
        r = b;
        return 1;
    }
    auto cont = [&](size_t k, unsigned char lo = 0x80, unsigned char hi = 0xBF) {
        return i + k < n && s[i + k] >= lo && s[i + k] <= hi;
    };
    if (b >= 0xC2 && b <= 0xDF && cont(1)) {
        r = (b & 0x1Fu) << 6 | (s[i + 1] & 0x3Fu);
        return 2;
    }
    if (b >= 0xE0 && b <= 0xEF) {
        unsigned char lo = b == 0xE0 ? 0xA0 : 0x80, hi = b == 0xED ? 0x9F : 0xBF;
        if (cont(1, lo, hi) && cont(2)) {
            r = (b & 0x0Fu) << 12 | (s[i + 1] & 0x3Fu) << 6 | (s[i + 2] & 0x3Fu);
            return 3;
        }
    }
    if (b >= 0xF0 && b <= 0xF4) {
        unsigned char lo = b == 0xF0 ? 0x90 : 0x80, hi = b == 0xF4 ? 0x8F : 0xBF;
        if (cont(1, lo, hi) && cont(2) && cont(3)) {
            r = (b & 0x07u) << 18 | (s[i + 1] & 0x3Fu) << 12 | (s[i + 2] & 0x3Fu) << 6 | (s[i + 3] & 0x3Fu);
            return 4;
        }
    }
    r = 0xFFFD;
    return 1;
}

inline bool isWord(uint32_t r) {
    return r == '_' || (r >= '0' && r <= '9') || (r >= 'a' && r <= 'z') || (r >= 'A' && r <= 'Z');
}
inline bool isLetter(uint32_t r) { return (r >= 'a' && r <= 'z') || (r >= 'A' && r <= 'Z'); }
inline bool notCtl(uint32_t r) { return r != 0 && r != '\n' && r != '\r'; }
inline bool isLineTerm(uint32_t r) { return r == '\n' || r == '\r'; }

enum Short : uint16_t { kD = 1, kND = 2, kW = 4, kNW = 8, kS = 16, kNS = 32, kL = 64, kNL = 128 };

bool shortHas(uint16_t m, uint32_t r) {
    if ((m & kD) && r >= '0' && r <= '9') return true;
    if ((m & kND) && notCtl(r) && !(r >= '0' && r <= '9')) return true;
    if ((m & kW) && isWord(r)) return true;
    if ((m & kNW) && notCtl(r) && !isWord(r)) return true;
    if ((m & kS) && notCtl(r) && r <= ' ') return true;
    if ((m & kNS) && r >= '!') return true;
    if ((m & kL) && isLetter(r)) return true;
    if ((m & kNL) && notCtl(r) && !isLetter(r)) return true;
    return false;
}

struct CharClass {
    bool negate = false;
    std::vector<std::pair<uint32_t, uint32_t>> ranges;
    uint16_t shorts = 0;
    bool fold = false;
    bool noNl = false;  // multiline: a negated class does not take a line terminator
    bool ascii[128] = {};

    bool raw(uint32_t r) const {
        auto it = std::upper_bound(ranges.begin(), ranges.end(), std::make_pair(r, UINT32_MAX));
        if (it != ranges.begin() && r <= std::prev(it)->second) return true;
        return shorts && shortHas(shorts, r);
    }
    bool slow(uint32_t r) const {
        if (noNl && negate && isLineTerm(r)) return false;
        bool in = raw(r);
        if (!in && fold) {
            uint32_t lo = lowerRune(r);
            if (lo != r && raw(lo))
                in = true;
            else {
                uint32_t up = upperRune(r);
                if (up != r && raw(up)) in = true;
            }
        }
        return in != negate;
    }
    void finish() {
        // sorted and merged, so a lookup is a binary search however many ranges a pattern lists
        std::sort(ranges.begin(), ranges.end());
        std::vector<std::pair<uint32_t, uint32_t>> merged;
        for (auto& rg : ranges) {
            if (!merged.empty() && rg.first <= merged.back().second + 1)
                merged.back().second = std::max(merged.back().second, rg.second);
            else
                merged.push_back(rg);
        }
        ranges = std::move(merged);
        for (uint32_t r = 0; r < 128; ++r) ascii[r] = slow(r);
    }
    bool has(uint32_t r) const { return r < 128 ? ascii[r] : slow(r); }
};

// ---- the tree --------------------------------------------------------------------------------------

enum Kind : uint8_t {
    NEmpty,
    NLit,
    NAny,
    NCls,
    NBol,
    NEol,
    NBos,
    NEos,
    NWordB,
    NNWordB,
    NBackref,
    NCap,
    NGroup,
    NLook,
    NCat,
    NAlt,
    NRep
};

struct Node {
    Kind kind = NEmpty;
    bool width = false;  // can only match a non-empty string (Spencer's HASWIDTH)
    bool lazy = false;
    uint8_t look = 0;  // 0 ahead, 1 negative ahead, 2 behind, 3 negative behind
    uint32_t rune = 0;
    int idx = 0;  // class index, group number
    int min = 0, max = 0;
    int lbLen = 0;
    std::vector<int> kids;
};

}  // namespace

enum Op : uint8_t {
    kChar,
    kStr,
    kAny,
    kClass,
    kSplit,
    kJmp,
    kSave,
    kClose,
    kBol,
    kEol,
    kBos,
    kEos,
    kWordB,
    kNWordB,
    kBackref,
    kLook,
    kSubEnd,
    kRepSimple,
    kCountInit,
    kCountLoop,
    kCountInc,
    kMatch
};

struct Inst {
    uint8_t op = 0;
    uint8_t flag = 0;  // lazy / negative / kind of look
    int32_t x = 0, y = 0, a = 0, b = 0, c = -1;
};

struct Regex::Prog {
    std::vector<Inst> code;
    std::vector<CharClass> classes;
    std::vector<std::string> strs;
    bool fold = false, multi = false;
    int ngroup = 0;
    int nregs = 0;       // 3 per group (pending start, start, end) + one per counter
    int nmemo = 0;       // memoised states
    bool memoOk = true;  // no backreference, no counted group loop
    bool anchored = false;
    bool hasFirst = false;
    bool first[256] = {};
    int lookDepth = 0;
    std::vector<std::string> musts;  // literals every match contains, longest first
    int runPc = -1;                  // the program opens with a greedy one-character loop here
    int runMin = 0;
};

namespace {

// ---- parse -----------------------------------------------------------------------------------------

struct Parser {
    std::string_view src;
    size_t pos = 0;
    int ngroup = 0;
    long size = 0;
    int lookDepthNow = 0, lookDepthMax = 0;
    std::vector<Node> nodes;
    std::vector<CharClass> classes;
    bool fold = false, multi = false;
    bool anyBackref = false;
    bool badLookbehind = false;

    [[noreturn]] void fail(const char* m) { throw ParseError{m}; }
    bool eof() const { return pos >= src.size(); }
    char peek() const { return eof() ? 0 : src[pos]; }

    void charge(int n) {
        size += n;
        if (size > kMaxSize) fail("regexp too big");
    }
    int add(Node n) {
        nodes.push_back(std::move(n));
        return static_cast<int>(nodes.size()) - 1;
    }
    int mk(Kind k, bool width = false) {
        Node n;
        n.kind = k;
        n.width = width;
        return add(std::move(n));
    }

    int parseAlt(int depth) {
        if (depth > kMaxDepth) fail("regexp too big");
        std::vector<int> br;
        charge(3);  // the closing node
        for (;;) {
            charge(3);  // BRANCH
            br.push_back(parseBranch(depth));
            if (peek() != '|' || eof()) break;
            ++pos;
        }
        if (br.size() == 1) return br[0];
        Node n;
        n.kind = NAlt;
        n.width = true;
        for (int b : br) n.width = n.width && nodes[static_cast<size_t>(b)].width;
        n.kids = std::move(br);
        return add(std::move(n));
    }

    int parseBranch(int depth) {
        std::vector<int> parts;
        int runBytes = 0;
        auto flush = [&] {
            if (runBytes) charge(4 + runBytes);
            runBytes = 0;
        };
        while (!eof() && peek() != '|' && peek() != ')') {
            int p = parsePiece(depth);
            const Node& pn = nodes[static_cast<size_t>(p)];
            if (pn.kind == NLit)
                runBytes += runeBytes(pn.rune);
            else
                flush();
            parts.push_back(p);
        }
        flush();
        if (parts.empty()) return mk(NEmpty);
        if (parts.size() == 1) return parts[0];
        Node n;
        n.kind = NCat;
        for (int p : parts) n.width = n.width || nodes[static_cast<size_t>(p)].width;
        n.kids = std::move(parts);
        return add(std::move(n));
    }

    bool readCount(long& v) {
        size_t p = pos;
        while (p < src.size() && std::isspace(static_cast<unsigned char>(src[p]))) ++p;
        bool neg = false;
        if (p < src.size() && (src[p] == '+' || src[p] == '-')) neg = src[p++] == '-';
        size_t d = p;
        long n = 0;
        while (p < src.size() && src[p] >= '0' && src[p] <= '9') {
            if (n < LONG_MAX / 10 - 10) n = n * 10 + (src[p] - '0');
            ++p;
        }
        if (p == d) return false;
        pos = p;
        v = neg ? -n : n;
        return true;
    }

    static int runeBytes(uint32_t r) { return r < 0x80 ? 1 : r < 0x800 ? 2 : r < 0x10000 ? 3 : 4; }

    void chargeAtom(const Node& a) {
        if (a.kind == NLit) charge(4 + runeBytes(a.rune));
    }

    int parsePiece(int depth) {
        int atom = parseAtom(depth);
        if (eof()) return atom;
        char op = peek();
        long mn = 0, mx = kInf;
        switch (op) {
            case '*': ++pos; break;
            case '+':
                ++pos;
                mn = 1;
                break;
            case '?':
                ++pos;
                mx = 1;
                break;
            case '{': {
                ++pos;
                long lo = 0, hi = 0;
                readCount(lo);
                if (peek() == '}' && !eof()) {
                    ++pos;
                    mn = lo;
                    mx = lo;
                } else if (peek() == ',' && !eof()) {
                    ++pos;
                    bool hasHi = readCount(hi);
                    if (peek() != '}' || eof()) fail("expected closing brace");
                    ++pos;
                    if (hasHi && hi < lo) fail("invalid repeat {n,m}");
                    mn = lo;
                    mx = hasHi ? hi : kInf;
                } else {
                    fail("expected comma or closing brace");
                }
                if (mn > INT_MAX)
                    mn = kCountCap;
                else if (mn < 0 || mn >= kCountCap)
                    mn = kCountCap - 1;
                if (mx < 0 && mx != kInf) mx = kInf;
                if (mx >= kCountCap) mx = kInf;
                if (mx >= 0 && mn > mx) mn = mx;
                break;
            }
            default: return atom;
        }
        if (op != '?' && !nodes[static_cast<size_t>(atom)].width) fail("* + {} operand could be empty");
        bool lazy = false;
        if (peek() == '?' && !eof()) {
            lazy = true;
            ++pos;
        }
        if (!eof() && (peek() == '*' || peek() == '+' || peek() == '?' || peek() == '{')) fail("nested *?+");
        chargeAtom(nodes[static_cast<size_t>(atom)]);
        {
            Kind ak = nodes[static_cast<size_t>(atom)].kind;
            bool simple = ak == NLit || ak == NAny || ak == NCls;
            if (op == '?')
                charge(9);
            else if (op == '{')
                charge(simple ? 7 : 10);
            else
                charge(simple ? 3 : 9);
        }
        Node n;
        n.kind = NRep;
        n.min = static_cast<int>(mn);
        n.max = static_cast<int>(mx);
        n.lazy = lazy;
        n.width = mn > 0 && nodes[static_cast<size_t>(atom)].width;
        n.kids = {atom};
        return add(std::move(n));
    }

    int lit(uint32_t r) {
        Node n;
        n.kind = NLit;
        n.width = true;
        n.rune = r;
        return add(std::move(n));
    }

    int parseAtom(int depth) {
        if (eof()) fail("internal error: unexpected end of input");
        unsigned char c = static_cast<unsigned char>(src[pos]);
        switch (c) {
            case '*':
            case '+':
            case '?':
            case '{': fail("? + * or { follows nothing");
            case '^':
                ++pos;
                charge(1);
                return mk(NBol);
            case '$':
                ++pos;
                charge(1);
                return mk(NEol);
            case '.':
                ++pos;
                charge(1);
                return mk(NAny, true);
            case '[': return parseClass();
            case '(': return parseGroup(depth);
            case '\\': return parseEscape();
            default: {
                uint32_t r;
                int w = decodeAt(reinterpret_cast<const unsigned char*>(src.data()), src.size(), pos, r);
                pos += static_cast<size_t>(w);
                return lit(r);
            }
        }
    }

    // True when the subtree always consumes the same number of characters; len receives it.
    bool fixedLen(int ni, int& len) {
        const Node& n = nodes[static_cast<size_t>(ni)];
        switch (n.kind) {
            case NEmpty:
            case NBol:
            case NEol:
            case NBos:
            case NEos:
            case NWordB:
            case NNWordB: return true;
            case NLit:
            case NAny:
            case NCls: ++len; return true;
            case NCap:
            case NGroup: return fixedLen(n.kids[0], len);
            case NCat:
                for (int k : n.kids)
                    if (!fixedLen(k, len)) return false;
                return true;
            default: return false;
        }
    }

    int parseGroup(int depth) {
        ++pos;         // (
        int kind = 0;  // 0 capture, 1 plain, 2 ahead, 3 !ahead, 4 behind, 5 !behind
        if (peek() == '?' && !eof()) {
            ++pos;
            char c = peek();
            if (c == ':' && !eof()) {
                ++pos;
                kind = 1;
            } else if (c == '=' && !eof()) {
                ++pos;
                kind = 2;
            } else if (c == '!' && !eof()) {
                ++pos;
                kind = 3;
            } else if (c == '<' && !eof()) {
                ++pos;
                if (peek() == '=' && !eof()) {
                    ++pos;
                    kind = 4;
                } else if (peek() == '!' && !eof()) {
                    ++pos;
                    kind = 5;
                } else {
                    fail("? + * or { follows nothing");
                }
            } else {
                fail("? + * or { follows nothing");
            }
        }
        int idx = 0;
        if (kind == 0) {
            if (++ngroup > kMaxGroups) fail("too many ()");
            idx = ngroup;
        }
        charge(kind == 0 ? 6 : kind >= 2 ? 3 : 0);
        bool isLook = kind >= 2;
        if (isLook) lookDepthMax = std::max(lookDepthMax, ++lookDepthNow);
        int body = parseAlt(depth + 1);
        if (isLook) --lookDepthNow;
        if (peek() != ')' || eof()) fail("unterminated ()");
        ++pos;
        Node n;
        n.kids = {body};
        switch (kind) {
            case 0:
                n.kind = NCap;
                n.idx = idx;
                n.width = nodes[static_cast<size_t>(body)].width;
                break;
            case 1:
                n.kind = NGroup;
                n.width = nodes[static_cast<size_t>(body)].width;
                break;
            default: {
                n.kind = NLook;
                n.look = static_cast<uint8_t>(kind - 2);
                if (kind >= 4) {
                    int len = 0;
                    n.lbLen = fixedLen(body, len) ? len : -1;
                    if (n.lbLen < 0) badLookbehind = true;
                }
            }
        }
        return add(std::move(n));
    }

    int parseEscape() {
        ++pos;
        if (eof()) fail("trailing \\");
        unsigned char c = static_cast<unsigned char>(src[pos]);
        switch (c) {
            case 'b':
                ++pos;
                charge(1);
                return mk(NWordB);
            case 'B':
                ++pos;
                charge(1);
                return mk(NNWordB);
            case 'A':
                ++pos;
                charge(1);
                return mk(NBos);
            case 'Z':
                ++pos;
                charge(1);
                return mk(NEos);
            default: break;
        }
        if (uint16_t sh = shorthand(static_cast<char>(c))) {
            ++pos;
            CharClass cc;
            cc.shorts = sh;
            return clsNode(std::move(cc));
        }
        if (c >= '1' && c <= '9') {
            ++pos;
            int idx = c - '0';
            if (idx > ngroup) fail("illegal backreference");
            anyBackref = true;
            Node n;
            n.kind = NBackref;
            n.idx = idx;
            charge(4);
            return add(std::move(n));
        }
        return lit(escapeRune(false, false));
    }

    int clsNode(CharClass cc) {
        cc.fold = fold;
        cc.noNl = multi;
        cc.finish();
        charge(4 + classMembers(cc));
        classes.push_back(std::move(cc));
        Node n;
        n.kind = NCls;
        n.width = true;
        n.idx = static_cast<int>(classes.size()) - 1;
        return add(std::move(n));
    }

    static int classMembers(const CharClass& c) {
        uint16_t b = c.shorts;
        uint16_t base = static_cast<uint16_t>((b & (kD | kW | kS | kL)) | ((b & kND) ? kD : 0) | ((b & kNW) ? kW : 0) |
                                              ((b & kNS) ? kS : 0) | ((b & kNL) ? kL : 0));
        int n = 0;
        for (uint32_t r = 1; r < 256; ++r) {
            bool in = base && shortHas(base, r);
            for (auto& rg : c.ranges)
                if (r >= rg.first && r <= rg.second) in = true;
            n += in;
        }
        return n;
    }

    static uint16_t shorthand(char c) {
        switch (c) {
            case 'd': return kD;
            case 'D': return kND;
            case 'w': return kW;
            case 'W': return kNW;
            case 's': return kS;
            case 'S': return kNS;
            case 'l': return kL;
            case 'L': return kNL;
            default: return 0;
        }
    }

    static bool isHex(char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; }

    std::string escRest(int digits) const {
        std::string t;
        for (int i = 0; i < digits && pos + static_cast<size_t>(i) < src.size(); ++i) {
            char c = src[pos + static_cast<size_t>(i)];
            t += c;
            if (!isHex(c)) break;
        }
        return t;
    }

    bool readHex(int n, uint32_t& v) {
        if (pos + static_cast<size_t>(n) > src.size()) return false;
        uint32_t x = 0;
        for (int i = 0; i < n; ++i) {
            char c = src[pos + static_cast<size_t>(i)];
            if (!isHex(c)) return false;
            x = x * 16 + static_cast<uint32_t>(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
        }
        pos += static_cast<size_t>(n);
        v = x;
        return true;
    }

    // The cursor is on the character after the backslash. deferZero: a NUL escape is accepted (the caller checks).
    uint32_t escapeRune(bool inClass, bool deferZero) {
        (void)inClass;
        char c = src[pos];
        auto hexEsc = [&](int digits) {
            char tag = c;
            ++pos;
            size_t start = pos;
            uint32_t v;
            if (!readHex(digits, v)) fail(("bad escape " + std::string(1, tag) + escRest(digits)).c_str());
            if (v > 0x1FFFFF || (v == 0 && !deferZero))
                fail(("bad character " + std::string(1, tag) + std::string(src.substr(start, pos - start))).c_str());
            return v;
        };
        switch (c) {
            case 'n': ++pos; return '\n';
            case 'r': ++pos; return '\r';
            case 't': ++pos; return '\t';
            case 'x': return hexEsc(2);
            case 'u': return hexEsc(4);
            case 'U': return hexEsc(6);
            default: break;
        }
        uint32_t r;
        int w = decodeAt(reinterpret_cast<const unsigned char*>(src.data()), src.size(), pos, r);
        pos += static_cast<size_t>(w);
        return r;
    }

    // One class member: a literal rune (isClass false) or a shorthand folded into cc. zeroOk: a NUL escape is allowed
    // here (the member starts a range).
    bool classItem(CharClass& cc, uint32_t& r, bool zeroOk) {
        if (peek() != '\\') {
            uint32_t v;
            int w = decodeAt(reinterpret_cast<const unsigned char*>(src.data()), src.size(), pos, v);
            pos += static_cast<size_t>(w);
            r = v;
            return false;
        }
        ++pos;
        if (eof()) fail("trailing \\");
        if (uint16_t sh = shorthand(src[pos])) {
            ++pos;
            cc.shorts |= sh;
            return true;
        }
        r = escapeRune(true, zeroOk);
        return false;
    }

    int parseClass() {
        ++pos;  // [
        CharClass cc;
        if (peek() == '^' && !eof()) {
            cc.negate = true;
            ++pos;
        }
        bool first = true;
        for (;;) {
            if (eof()) fail("unmatched []");
            if (peek() == ']' && !first) {
                ++pos;
                break;
            }
            first = false;
            // A NUL escape is accepted only where a '-' follows it.
            size_t save = pos;
            uint32_t lo = 0;
            bool isShort;
            {
                // look ahead for the '-' that excuses a NUL escape
                bool zeroOk = false;
                if (peek() == '\\' && pos + 1 < src.size() &&
                    (src[pos + 1] == 'x' || src[pos + 1] == 'u' || src[pos + 1] == 'U')) {
                    size_t p = pos + 2;
                    int digits = src[pos + 1] == 'x' ? 2 : src[pos + 1] == 'u' ? 4 : 6;
                    size_t q = p + static_cast<size_t>(digits);
                    zeroOk = q < src.size() && src[q] == '-';
                }
                isShort = classItem(cc, lo, zeroOk);
            }
            (void)save;
            if (isShort) continue;
            if (peek() == '-' && !eof() && pos + 1 < src.size() && src[pos + 1] != ']') {
                ++pos;
                uint32_t hi = 0;
                CharClass scratch;
                bool endShort = classItem(scratch, hi, false);
                if (endShort) {  // [a-\s]: the '-' and the shorthand are plain members
                    cc.ranges.push_back({lo, lo});
                    cc.ranges.push_back({'-', '-'});
                    cc.shorts |= scratch.shorts;
                    continue;
                }
                if (hi < lo) fail("invalid [] range");
                cc.ranges.push_back({lo, hi});
                continue;
            }
            cc.ranges.push_back({lo, lo});
        }
        return clsNode(std::move(cc));
    }
};

// ---- compile ---------------------------------------------------------------------------------------

struct Compiler {
    Parser& P;
    Regex::Prog& prog;
    int counters = 0;
    explicit Compiler(Parser& p, Regex::Prog& g) : P(p), prog(g) {}

    int here() const { return static_cast<int>(prog.code.size()); }
    int emit(Inst i) {
        prog.code.push_back(i);
        return here() - 1;
    }
    Inst mk(Op op, int x = 0, int y = 0) {
        Inst i;
        i.op = op;
        i.x = x;
        i.y = y;
        return i;
    }

    // A one-character atom a counted loop can run in place.
    bool simpleAtom(const Node& n) const { return n.kind == NLit || n.kind == NAny || n.kind == NCls; }

    void gen(int ni) {
        const Node& n = P.nodes[static_cast<size_t>(ni)];
        switch (n.kind) {
            case NEmpty: break;
            case NLit: {
                Inst i = mk(kChar, static_cast<int>(prog.fold ? foldRune(n.rune) : n.rune));
                emit(i);
                break;
            }
            case NAny: emit(mk(kAny)); break;
            case NCls: emit(mk(kClass, n.idx)); break;
            case NBol: emit(mk(kBol)); break;
            case NEol: emit(mk(kEol)); break;
            case NBos: emit(mk(kBos)); break;
            case NEos: emit(mk(kEos)); break;
            case NWordB: emit(mk(kWordB)); break;
            case NNWordB: emit(mk(kNWordB)); break;
            case NBackref:
                prog.memoOk = false;
                emit(mk(kBackref, n.idx));
                break;
            case NCap:
                emit(mk(kSave, n.idx));
                gen(n.kids[0]);
                emit(mk(kClose, n.idx));
                break;
            case NGroup: gen(n.kids[0]); break;
            case NCat:
                for (size_t k = 0; k < n.kids.size(); ++k) {
                    // fold a run of plain characters into one string compare
                    size_t j = k;
                    std::string run;
                    while (!prog.fold && j < n.kids.size() && P.nodes[static_cast<size_t>(n.kids[j])].kind == NLit &&
                           P.nodes[static_cast<size_t>(n.kids[j])].rune != 0xFFFD) {
                        appendUtf8(run, P.nodes[static_cast<size_t>(n.kids[j])].rune);
                        ++j;
                    }
                    if (j - k >= 2) {
                        prog.strs.push_back(run);
                        emit(mk(kStr, static_cast<int>(prog.strs.size()) - 1));
                        k = j - 1;
                    } else {
                        gen(n.kids[k]);
                    }
                }
                break;
            case NAlt: {
                std::vector<int> jmps;
                for (size_t k = 0; k < n.kids.size(); ++k) {
                    if (k + 1 < n.kids.size()) {
                        int sp = emit(mk(kSplit));
                        prog.code[static_cast<size_t>(sp)].c = prog.nmemo++;
                        prog.code[static_cast<size_t>(sp)].x = here();
                        gen(n.kids[k]);
                        jmps.push_back(emit(mk(kJmp)));
                        prog.code[static_cast<size_t>(sp)].y = here();
                    } else {
                        gen(n.kids[k]);
                    }
                }
                for (int j : jmps) prog.code[static_cast<size_t>(j)].x = here();
                break;
            }
            case NLook: genLook(n); break;
            case NRep: genRep(n); break;
        }
    }

    static void appendUtf8(std::string& s, uint32_t r) {
        if (r < 0x80) {
            s += static_cast<char>(r);
        } else if (r < 0x800) {
            s += static_cast<char>(0xC0 | r >> 6);
            s += static_cast<char>(0x80 | (r & 0x3F));
        } else if (r < 0x10000) {
            s += static_cast<char>(0xE0 | r >> 12);
            s += static_cast<char>(0x80 | ((r >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (r & 0x3F));
        } else {
            s += static_cast<char>(0xF0 | r >> 18);
            s += static_cast<char>(0x80 | ((r >> 12) & 0x3F));
            s += static_cast<char>(0x80 | ((r >> 6) & 0x3F));
            s += static_cast<char>(0x80 | (r & 0x3F));
        }
    }

    void genLook(const Node& n) {
        Inst i = mk(kLook);
        i.flag = n.look;
        i.a = n.lbLen;
        int at = emit(i);
        gen(n.kids[0]);
        emit(mk(kSubEnd));
        prog.code[static_cast<size_t>(at)].x = here();
    }

    void genRep(const Node& n) {
        const Node& atom = P.nodes[static_cast<size_t>(n.kids[0])];
        if (n.max == 0) return;  // x{0}: matches nothing, sets nothing
        if (simpleAtom(atom)) {
            Inst i = mk(kRepSimple);
            i.flag = n.lazy ? 1 : 0;
            i.a = n.min;
            i.b = n.max;
            i.c = prog.nmemo++;
            if (atom.kind == NLit) {
                i.x = 0;
                i.y = static_cast<int>(prog.fold ? foldRune(atom.rune) : atom.rune);
            } else if (atom.kind == NAny) {
                i.x = 1;
            } else {
                i.x = 2;
                i.y = atom.idx;
            }
            emit(i);
            return;
        }
        if (n.min == 1 && n.max == 1) {
            gen(n.kids[0]);
            return;
        }
        if (n.min == 0 && n.max == 1) {
            int sp = emit(mk(kSplit));
            prog.code[static_cast<size_t>(sp)].c = prog.nmemo++;
            int body = here();
            gen(n.kids[0]);
            int out = here();
            Inst& s = prog.code[static_cast<size_t>(sp)];
            s.x = n.lazy ? out : body;
            s.y = n.lazy ? body : out;
            return;
        }
        if (n.min == 0 && n.max == kInf) {
            int sp = emit(mk(kSplit));
            prog.code[static_cast<size_t>(sp)].c = prog.nmemo++;
            int body = here();
            gen(n.kids[0]);
            emit(mk(kJmp, sp));
            int out = here();
            Inst& s = prog.code[static_cast<size_t>(sp)];
            s.x = n.lazy ? out : body;
            s.y = n.lazy ? body : out;
            return;
        }
        if (n.min == 1 && n.max == kInf) {
            int body = here();
            gen(n.kids[0]);
            int sp = emit(mk(kSplit));
            prog.code[static_cast<size_t>(sp)].c = prog.nmemo++;
            int out = here();
            Inst& s = prog.code[static_cast<size_t>(sp)];
            s.x = n.lazy ? out : body;
            s.y = n.lazy ? body : out;
            return;
        }
        // x{n,m}: a counter register per loop
        prog.memoOk = false;
        int reg = 3 * (P.ngroup + 1) + counters++;
        emit(mk(kCountInit, reg));
        Inst loop = mk(kCountLoop, reg);
        loop.a = n.min;
        loop.b = n.max;
        loop.flag = n.lazy ? 1 : 0;
        int lp = emit(loop);
        gen(n.kids[0]);
        emit(mk(kCountInc, reg, lp));
        prog.code[static_cast<size_t>(lp)].y = here();
    }
};

// ---- first-byte filter -----------------------------------------------------------------------------

struct FirstSet {
    bool b[256] = {};
    bool nullable = false;
    bool any = false;  // unknown: no filtering
};

void addHigh(FirstSet& f) {
    for (int i = 0x80; i < 256; ++i) f.b[i] = true;
}

FirstSet firstOf(Parser& P, int ni, bool fold) {
    const Node& n = P.nodes[static_cast<size_t>(ni)];
    FirstSet f;
    switch (n.kind) {
        case NLit: {
            uint32_t r = n.rune;
            if (r < 0x80) {
                f.b[r] = true;
                if (fold) {
                    f.b[static_cast<unsigned char>(std::tolower(static_cast<int>(r)))] = true;
                    f.b[static_cast<unsigned char>(std::toupper(static_cast<int>(r)))] = true;
                }
                if (fold && (r == 'k' || r == 'K' || r == 's' || r == 'S')) addHigh(f);
            } else {
                addHigh(f);
                if (fold) {
                    for (uint32_t c : {lowerRune(r), upperRune(r)})
                        if (c < 0x80) f.b[c] = true;
                }
            }
            return f;
        }
        case NAny:
            for (int i = 0; i < 256; ++i) f.b[i] = i != '\n' && i != '\r';
            return f;
        case NCls: {
            const CharClass& c = P.classes[static_cast<size_t>(n.idx)];
            for (uint32_t r = 0; r < 128; ++r) f.b[r] = c.ascii[r];
            addHigh(f);
            return f;
        }
        case NBol:
        case NEol:
        case NBos:
        case NEos:
        case NWordB:
        case NNWordB:
        case NLook:
        case NEmpty: f.nullable = true; return f;
        case NBackref:
            f.any = true;
            f.nullable = true;
            return f;
        case NCap:
        case NGroup: return firstOf(P, n.kids[0], fold);
        case NCat: {
            f.nullable = true;
            for (int k : n.kids) {
                FirstSet s = firstOf(P, k, fold);
                for (int i = 0; i < 256; ++i) f.b[i] = f.b[i] || s.b[i];
                f.any = f.any || s.any;
                if (!s.nullable) {
                    f.nullable = false;
                    break;
                }
            }
            return f;
        }
        case NAlt:
            for (int k : n.kids) {
                FirstSet s = firstOf(P, k, fold);
                for (int i = 0; i < 256; ++i) f.b[i] = f.b[i] || s.b[i];
                f.any = f.any || s.any;
                f.nullable = f.nullable || s.nullable;
            }
            return f;
        case NRep: {
            f = firstOf(P, n.kids[0], fold);
            if (n.min == 0) f.nullable = true;
            return f;
        }
    }
    return f;
}

// ---- run -------------------------------------------------------------------------------------------

// A literal every match must contain (Spencer's regmust): the longest run of plain characters on the required path.
void mustCollect(Parser& P, int ni, std::vector<std::string>& best) {
    const Node& n = P.nodes[static_cast<size_t>(ni)];
    auto consider = [&](const std::string& run) {
        if (!run.empty() && std::find(best.begin(), best.end(), run) == best.end()) best.push_back(run);
    };
    switch (n.kind) {
        case NLit: {
            std::string t;
            if (n.rune == 0xFFFD) break;  // stands for any byte that is not UTF-8: not a literal to look for
            Compiler::appendUtf8(t, n.rune);
            consider(t);
            break;
        }
        case NCap:
        case NGroup: mustCollect(P, n.kids[0], best); break;
        case NRep:
            if (n.min >= 1) mustCollect(P, n.kids[0], best);
            break;
        case NCat: {
            std::string run;
            for (int k : n.kids) {
                const Node& c = P.nodes[static_cast<size_t>(k)];
                if (c.kind == NLit && c.rune != 0xFFFD) {
                    Compiler::appendUtf8(run, c.rune);
                    continue;
                }
                consider(run);
                run.clear();
                mustCollect(P, k, best);
            }
            consider(run);
            break;
        }
        default: break;
    }
}

enum BtKind : uint8_t { BBranch, BUndo, BRepG, BRepL };

struct Bt {
    uint8_t kind;
    int32_t pc, pos, a = 0, b = 0;  // b: where a greedy loop's run ended
};

struct Matcher {
    const Regex::Prog& P;
    const unsigned char* s;
    size_t n;
    Budget& budget;
    std::vector<Bt> stack;
    std::vector<int32_t> regs;
    std::vector<uint64_t> visited;
    bool memoOn = false;
    int64_t steps = 0;
    bool abort = false;
    int start = 0, lastStart = 0;
    int matchEnd = 0;
    int firstRunEnd = -1;  // where the program's opening loop stopped at this start
    std::vector<int32_t> runLo, runHi, sweepEnd, sweepLow;
    size_t stackCap;

    Matcher(const Regex::Prog& p, std::string_view str, Budget& b)
        : P(p),
          s(reinterpret_cast<const unsigned char*>(str.data())),
          n(str.size()),
          budget(b),
          regs(static_cast<size_t>(p.nregs), -1) {
        stackCap = 4'000'000 + n * 8;
        runLo.assign(static_cast<size_t>(p.nmemo), -1);
        runHi.assign(static_cast<size_t>(p.nmemo), -1);
        sweepEnd.assign(static_cast<size_t>(p.nmemo), -1);
        sweepLow.assign(static_cast<size_t>(p.nmemo), -1);
    }

    // visit() for a loop's continuation at q when the run ended at e.
    bool visitRep(int id, int q, int e) {
        if (!memoOn) return false;
        if (visit(id, q)) return true;
        size_t i = static_cast<size_t>(id);
        if (sweepEnd[i] == e) {
            if (q < sweepLow[i]) sweepLow[i] = q;
        } else {
            sweepEnd[i] = e;
            sweepLow[i] = q;
        }
        return false;
    }

    int width(int pos, uint32_t& r) const {
        if (static_cast<size_t>(pos) >= n) return 0;
        return decodeAt(s, n, static_cast<size_t>(pos), r);
    }

    // Start of the character that ends at pos (not before lo).
    int prevStart(int pos, int lo) const {
        if (pos <= lo) return -1;
        if (s[pos - 1] < 0x80) return pos - 1;
        for (int q = std::max(lo, pos - 4); q < pos; ++q) {
            uint32_t r;
            if (decodeAt(s, n, static_cast<size_t>(q), r) == pos - q) return q;
        }
        return pos - 1;
    }

    bool atomAt(const Inst& in, int pos, int& w) const {
        uint32_t r;
        w = width(pos, r);
        if (!w) return false;
        switch (in.x) {
            case 0: return r == static_cast<uint32_t>(in.y) || (P.fold && foldRune(r) == static_cast<uint32_t>(in.y));
            case 1: return !isLineTerm(r);
            default: return P.classes[static_cast<size_t>(in.y)].has(r);
        }
    }

    void setReg(int i, int32_t v) {
        if (regs[static_cast<size_t>(i)] == v) return;
        stack.push_back({BUndo, i, 0, regs[static_cast<size_t>(i)]});
        regs[static_cast<size_t>(i)] = v;
    }

    bool visit(int id, int pos) {  // true when already seen
        if (!memoOn) return false;
        size_t bit = static_cast<size_t>(id) * (n + 1) + static_cast<size_t>(pos);
        uint64_t& w = visited[bit >> 6];
        uint64_t m = uint64_t(1) << (bit & 63);
        if (w & m) return true;
        w |= m;
        return false;
    }

    void maybeMemo() {
        if (memoOn || !P.memoOk || P.nmemo == 0 || steps < 2048) return;
        size_t bits = static_cast<size_t>(P.nmemo) * (n + 1);
        if (bits > (size_t(1) << 28)) return;
        visited.assign((bits + 63) / 64, 0);
        memoOn = true;
    }

    // Pops back to base, undoing registers, without resuming anything.
    void unwindTo(size_t base) {
        while (stack.size() > base) {
            Bt& e = stack.back();
            if (e.kind == BUndo) regs[static_cast<size_t>(e.pc)] = e.a;
            stack.pop_back();
        }
    }
    void keepUndos(size_t base) {
        size_t w = base;
        for (size_t r = base; r < stack.size(); ++r)
            if (stack[r].kind == BUndo) stack[w++] = stack[r];
        stack.resize(w);
    }

    bool charge(int64_t k = 1) {
        steps += k;
        budget.left -= k;
        if (budget.left <= 0 || stack.size() > stackCap) {
            abort = true;
            return false;
        }
        return true;
    }

    // Runs from pc at pos until kMatch/kSubEnd (true) or until the choice points above base are spent (false).
    // mustEnd >= 0: a lookbehind body must end exactly there.
    bool run(int pc, int pos, size_t base, int mustEnd, int depth) {
        const std::vector<Inst>& code = P.code;
        for (;;) {
            if (!charge()) goto fail;
            if ((steps & 1023) == 0) maybeMemo();
            {
                const Inst& in = code[static_cast<size_t>(pc)];
                switch (in.op) {
                    case kChar: {
                        uint32_t r;
                        int w = width(pos, r);
                        if (!w) goto fail;
                        if (r != static_cast<uint32_t>(in.x) && !(P.fold && foldRune(r) == static_cast<uint32_t>(in.x)))
                            goto fail;
                        pos += w;
                        ++pc;
                        continue;
                    }
                    case kStr: {
                        const std::string& t = P.strs[static_cast<size_t>(in.x)];
                        if (n - static_cast<size_t>(pos) < t.size() || std::memcmp(s + pos, t.data(), t.size()) != 0)
                            goto fail;
                        pos += static_cast<int>(t.size());
                        ++pc;
                        continue;
                    }
                    case kAny: {
                        uint32_t r;
                        int w = width(pos, r);
                        if (!w || isLineTerm(r)) goto fail;
                        pos += w;
                        ++pc;
                        continue;
                    }
                    case kClass: {
                        uint32_t r;
                        int w = width(pos, r);
                        if (!w || !P.classes[static_cast<size_t>(in.x)].has(r)) goto fail;
                        pos += w;
                        ++pc;
                        continue;
                    }
                    case kJmp: pc = in.x; continue;
                    case kSplit:
                        if (depth == 0 && visit(in.c, pos)) goto fail;
                        stack.push_back({BBranch, in.y, pos, 0});
                        pc = in.x;
                        continue;
                    case kSave:
                        setReg(3 * in.x, pos);
                        ++pc;
                        continue;
                    case kClose:
                        setReg(3 * in.x + 1, regs[static_cast<size_t>(3 * in.x)]);
                        setReg(3 * in.x + 2, pos);
                        ++pc;
                        continue;
                    case kBol:
                        if (pos != 0) {
                            if (!P.multi) goto fail;
                            int q = prevStart(pos, 0);
                            uint32_t r;
                            width(q, r);
                            if (!isLineTerm(r)) goto fail;
                            // The gap inside a \r\n (or \n\r) pair that follows ordinary text is not a line start; the pairs
                            // after it in a run of terminators are not treated as pairs.
                            if (static_cast<size_t>(pos) != n) {
                                uint32_t c;
                                width(pos, c);
                                if (isLineTerm(c) && c != r) {
                                    uint32_t b2 = '\n';
                                    if (q > 0) width(prevStart(q, 0), b2);
                                    if (!isLineTerm(b2)) goto fail;
                                }
                            }
                        }
                        ++pc;
                        continue;
                    case kEol:
                        if (static_cast<size_t>(pos) != n) {
                            if (!P.multi) goto fail;
                            uint32_t r;
                            width(pos, r);
                            if (!isLineTerm(r)) goto fail;
                        }
                        ++pc;
                        continue;
                    case kBos:
                        if (pos != 0) goto fail;
                        ++pc;
                        continue;
                    case kEos:
                        if (static_cast<size_t>(pos) != n) goto fail;
                        ++pc;
                        continue;
                    case kWordB:
                    case kNWordB: {
                        bool before = false, after = false, termBefore = false, termAfter = false;
                        if (pos > 0) {
                            uint32_t r;
                            width(prevStart(pos, 0), r);
                            before = isWord(r);
                            termBefore = isLineTerm(r);
                        }
                        if (static_cast<size_t>(pos) < n) {
                            uint32_t r;
                            width(pos, r);
                            after = isWord(r);
                            termAfter = isLineTerm(r);
                        }
                        bool edge = before != after;
                        // multiline: a line terminator with a neighbour on the other side is a boundary too
                        if (P.multi && ((termBefore && pos < static_cast<int>(n)) || (termAfter && pos > 0)))
                            edge = true;
                        if (edge != (in.op == kWordB)) goto fail;
                        ++pc;
                        continue;
                    }
                    case kBackref: {
                        int32_t cs = regs[static_cast<size_t>(3 * in.x + 1)],
                                ce = regs[static_cast<size_t>(3 * in.x + 2)];
                        if (cs < 0) goto fail;
                        size_t len = static_cast<size_t>(ce - cs);
                        if (static_cast<size_t>(pos) + len > n) goto fail;
                        if (std::memcmp(s + pos, s + cs, len) != 0) {
                            if (!P.fold || !foldEqual(s + pos, s + cs, len)) goto fail;
                        }
                        if (!charge(static_cast<int64_t>(len))) goto fail;
                        pos += static_cast<int>(len);
                        ++pc;
                        continue;
                    }
                    case kLook: {
                        bool behind = in.flag >= 2, neg = (in.flag & 1) != 0;
                        int at = pos;
                        bool ok = true;
                        if (behind) {
                            for (int k = 0; k < in.a && ok; ++k) {
                                at = prevStart(at, 0);
                                if (at < 0) ok = false;
                            }
                        }
                        bool hit = false;
                        if (ok) {
                            size_t b2 = stack.size();
                            hit = run(pc + 1, behind ? at : pos, b2, behind ? pos : -1, depth + 1);
                            if (abort) goto fail;
                            if (hit) {
                                if (neg)
                                    unwindTo(b2);
                                else
                                    keepUndos(b2);
                            }
                        }
                        if (hit == neg) goto fail;
                        pc = in.x;
                        continue;
                    }
                    case kSubEnd:
                        if (mustEnd >= 0 && pos != mustEnd) goto fail;
                        return true;
                    case kMatch: matchEnd = pos; return true;
                    case kRepSimple: {
                        if (in.flag) {  // lazy
                            int cur = pos, cnt = 0, w;
                            while (cnt < in.a) {
                                if (!atomAt(in, cur, w)) goto fail;
                                cur += w;
                                ++cnt;
                            }
                            if (!charge(cnt)) goto fail;
                            if (in.b == kInf || cnt < in.b) stack.push_back({BRepL, pc, cur, cnt});
                            if (depth == 0 && visit(in.c, cur)) goto fail;
                            pos = cur;
                            ++pc;
                            continue;
                        }
                        int cur = pos, cnt = 0, w, minPos = in.a == 0 ? pos : -1;
                        size_t ri = static_cast<size_t>(in.c);
                        if (in.b == kInf && in.a <= 1 && depth == 0 && runLo[ri] >= 0 && pos >= runLo[ri] &&
                            pos <= runHi[ri]) {
                            cur = runHi[ri];
                            if (in.a == 1) {
                                if (pos >= cur) goto fail;
                                atomAt(in, pos, w);
                                minPos = pos + w;
                            }
                            if (!charge(2)) goto fail;
                        } else {
                            while (in.b == kInf || cnt < in.b) {
                                if (!atomAt(in, cur, w)) break;
                                cur += w;
                                ++cnt;
                                if (cnt == in.a) minPos = cur;
                            }
                            if (!charge(cnt)) goto fail;
                            if (cnt < in.a) goto fail;
                            if (in.b == kInf && depth == 0 && cur > pos) {
                                runLo[ri] = pos;
                                runHi[ri] = cur;
                            }
                        }
                        if (pc == P.runPc && depth == 0 && firstRunEnd < 0) firstRunEnd = cur;
                        if (cur > minPos) stack.push_back({BRepG, pc, cur, minPos, cur});
                        if (depth == 0 && visitRep(in.c, cur, cur)) goto fail;
                        pos = cur;
                        ++pc;
                        continue;
                    }
                    case kCountInit:
                        setReg(in.x, 0);
                        ++pc;
                        continue;
                    case kCountLoop: {
                        int cnt = regs[static_cast<size_t>(in.x)];
                        if (cnt < in.a) {
                            ++pc;
                        } else if (in.b != kInf && cnt >= in.b) {
                            pc = in.y;
                        } else if (in.flag) {
                            stack.push_back({BBranch, pc + 1, pos, 0});
                            pc = in.y;
                        } else {
                            stack.push_back({BBranch, in.y, pos, 0});
                            ++pc;
                        }
                        continue;
                    }
                    case kCountInc:
                        setReg(in.x, regs[static_cast<size_t>(in.x)] + 1);
                        pc = in.y;
                        continue;
                    default: goto fail;
                }
            }
        fail:
            for (;;) {
                if (stack.size() == base) return false;
                Bt e = stack.back();
                stack.pop_back();
                if (e.kind == BUndo) {
                    regs[static_cast<size_t>(e.pc)] = e.a;
                    continue;
                }
                if (abort) continue;
                if (e.kind == BBranch) {
                    pc = e.pc;
                    pos = e.pos;
                    break;
                }
                const Inst& in = code[static_cast<size_t>(e.pc)];
                if (e.kind == BRepG) {
                    int q = prevStart(e.pos, e.a);
                    if (q < 0) continue;
                    // a sweep from this run end has already been through everything down to sweepLow
                    if (depth == 0 && memoOn && sweepEnd[static_cast<size_t>(in.c)] == e.b &&
                        q >= sweepLow[static_cast<size_t>(in.c)]) {
                        q = prevStart(sweepLow[static_cast<size_t>(in.c)], e.a);
                        if (q < 0) continue;
                    }
                    if (q > e.a) stack.push_back({BRepG, e.pc, q, e.a, e.b});
                    if (!charge()) continue;
                    if (depth == 0 && visitRep(in.c, q, e.b)) continue;
                    pc = e.pc + 1;
                    pos = q;
                    break;
                }
                // BRepL: one more atom
                int w;
                if (!atomAt(in, e.pos, w)) continue;
                int cur = e.pos + w, cnt = e.a + 1;
                if (in.b == kInf || cnt < in.b) stack.push_back({BRepL, e.pc, cur, cnt});
                if (!charge()) continue;
                if (depth == 0 && visit(in.c, cur)) continue;
                pc = e.pc + 1;
                pos = cur;
                break;
            }
        }
    }

    static bool foldEqual(const unsigned char* a, const unsigned char* b, size_t len) {
        size_t i = 0;
        while (i < len) {
            uint32_t ra, rb;
            int wa = decodeAt(a, len, i, ra), wb = decodeAt(b, len, i, rb);
            if (wa != wb || (ra != rb && lowerRune(ra) != lowerRune(rb))) return false;
            i += static_cast<size_t>(wa);
        }
        return true;
    }
};

}  // namespace

Regex::Regex() = default;
Regex::~Regex() = default;

std::shared_ptr<Regex> Regex::compile(std::string_view pattern, std::string_view flags, std::string& err) {
    auto re = std::shared_ptr<Regex>(new Regex());
    auto prog = std::make_unique<Prog>();
    // Letters are applied in order and case-insensitively; 's' clears the multiline bit.
    for (char f : flags) {
        char lc = static_cast<char>(std::tolower(static_cast<unsigned char>(f)));
        if (lc == 'g')
            re->global_ = true;
        else if (lc == 'i')
            prog->fold = true;
        else if (lc == 'm')
            prog->multi = true;
        else if (lc == 's')
            prog->multi = false;
    }
    bool ok = true;
    auto build = [&] {
        try {
            Parser p;
            p.src = pattern;
            p.fold = prog->fold;
            p.multi = prog->multi;
            int root = p.parseAlt(0);
            if (p.pos < p.src.size()) {
                if (p.src[p.pos] == ')') throw ParseError{"unmatched ()"};
                throw ParseError{"internal error: junk on end"};
            }
            if (p.badLookbehind) throw ParseError{"illegal lookbehind (non-constant length)"};
            prog->ngroup = p.ngroup;
            prog->nregs = 3 * (p.ngroup + 1);
            Compiler c(p, *prog);
            c.gen(root);
            prog->code.push_back([] {
                Inst i;
                i.op = kMatch;
                return i;
            }());
            prog->nregs += c.counters;
            prog->lookDepth = p.lookDepthMax;
            // first-byte filter and anchoring
            FirstSet f = firstOf(p, root, prog->fold);
            if (!f.nullable && !f.any) {
                prog->hasFirst = true;
                std::memcpy(prog->first, f.b, sizeof f.b);
            }
            if (!prog->fold) {
                mustCollect(p, root, prog->musts);
                std::stable_sort(prog->musts.begin(), prog->musts.end(),
                                 [](const std::string& a, const std::string& b) { return a.size() > b.size(); });
                if (prog->musts.size() > 3) prog->musts.resize(3);
            }
            if (prog->memoOk) {
                int pc0 = 0;
                while (prog->code[static_cast<size_t>(pc0)].op == kSave) ++pc0;
                const Inst& i0 = prog->code[static_cast<size_t>(pc0)];
                if (i0.op == kRepSimple && !i0.flag && i0.b == kInf) {
                    prog->runPc = pc0;
                    prog->runMin = i0.a;
                }
            }
            const Node* h = &p.nodes[static_cast<size_t>(root)];
            while ((h->kind == NCat || h->kind == NCap || h->kind == NGroup) && !h->kids.empty())
                h = &p.nodes[static_cast<size_t>(h->kids[0])];
            prog->anchored = h->kind == NBos || (h->kind == NBol && !prog->multi);
            re->ngroup_ = p.ngroup;
            prog->classes = std::move(p.classes);
        } catch (const ParseError& e) {
            err = e.msg;
            ok = false;
        }
    };
    // The parser and the code generator recurse with the pattern's nesting.
    deepStack(pattern.size() * 384 + 65536, build);
    if (!ok) return nullptr;
    re->prog_ = std::move(prog);
    return re;
}

Found Regex::find(std::string_view s, int from, int lastStart, Budget& budget, Match& out) const {
    const Prog& P = *prog_;
    if (from < 0) from = 0;
    int len = static_cast<int>(s.size());
    if (lastStart < 0 || lastStart > len) lastStart = len;
    if (P.anchored && from > 0) return Found::No;
    for (const std::string& m : P.musts)
        if (static_cast<size_t>(from) > s.size() || s.find(m, static_cast<size_t>(from)) == std::string_view::npos)
            return Found::No;
    Found result = Found::No;
    auto body = [&] {
        Matcher m(P, s, budget);
        m.lastStart = lastStart;
        const unsigned char* u = reinterpret_cast<const unsigned char*>(s.data());
        for (int start = from; start <= lastStart;) {
            if (P.hasFirst) {
                // skip positions whose first byte cannot begin a match
                while (start <= lastStart && (start >= len || !P.first[u[start]])) {
                    if (start >= len) {
                        start = lastStart + 1;
                        break;
                    }
                    uint32_t r;
                    start += decodeAt(u, s.size(), static_cast<size_t>(start), r);
                }
                if (start > lastStart) break;
            }
            m.start = start;
            m.firstRunEnd = -1;
            std::fill(m.regs.begin(), m.regs.end(), -1);
            m.stack.clear();
            bool hit = m.run(0, start, 0, -1, 0);
            if (m.abort) {
                result = Found::OutOfBudget;
                return;
            }
            if (hit && !(start == lastStart && m.matchEnd != start)) {
                out.start = start;
                out.end = m.matchEnd;
                for (int g = 1; g <= ngroup_; ++g) {
                    out.g[g].s = m.regs[static_cast<size_t>(3 * g + 1)];
                    out.g[g].e = m.regs[static_cast<size_t>(3 * g + 2)];
                }
                result = Found::Yes;
                return;
            }
            if (P.anchored) break;
            if (start >= len) break;
            uint32_t r;
            int next = start + decodeAt(u, s.size(), static_cast<size_t>(start), r);
            // The opening loop already tried every continuation from the rest of its run: starts inside it cannot match.
            if (P.runPc >= 0 && m.firstRunEnd > next) {
                next = m.firstRunEnd;
                if (P.runMin == 0 && next < len) next += decodeAt(u, s.size(), static_cast<size_t>(next), r);
            }
            start = next;
        }
    };
    // Lookaround nests as deep as the pattern does.
    if (P.lookDepth <= 8)
        body();
    else
        deepStack(static_cast<size_t>(P.lookDepth) * 1024 + 65536, body);
    return result;
}

}  // namespace within::vm::dmre
