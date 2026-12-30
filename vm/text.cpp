#include "text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace within::vm {

std::string formatNum(float f) {
    double d = f;
    if (std::isnan(d)) return std::signbit(d) ? "-nan" : "nan";
    if (std::isinf(d)) return d > 0 ? "inf" : "-inf";
    char buf[64];
    if (std::trunc(d) == d && std::fabs(d) <= 16777216.0) {
        std::snprintf(buf, sizeof buf, "%lld", static_cast<long long>(d));
        return buf;
    }
    std::snprintf(buf, sizeof buf, "%.6g", d);
    return buf;
}

std::string formatDigits(float f, int digits) {
    if (!std::isfinite(f)) return formatNum(f);
    char buf[192];
    std::snprintf(buf, sizeof buf, "%.*g", std::clamp(digits, 1, 150), double(f));
    return buf;
}

std::string pronoun(std::string_view gender, unsigned char sel) {
    static const char* const words[4][5] = {{"it", "its", "its", "it", "itself"},
                                            {"he", "his", "his", "him", "himself"},
                                            {"she", "her", "hers", "her", "herself"},
                                            {"they", "their", "theirs", "them", "themselves"}};
    const auto& w = words[gender == "male" ? 1 : gender == "female" ? 2 : gender == "plural" ? 3 : 0];
    if (sel == SelHim || sel == SelHimself) return w[sel == SelHim ? 3 : 4];
    std::string s = w[(sel - SelHe) / 2];
    if ((sel - SelHe) % 2) s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}

std::string ordinalSuffix(long n) {
    if (n < 0) n = -n;
    if (n % 100 >= 11 && n % 100 <= 13) return "th";
    switch (n % 10) {
        case 1: return "st";
        case 2: return "nd";
        case 3: return "rd";
        default: return "th";
    }
}

std::string romanNumeral(long n) {
    if (n == 0) return "";
    if (n < 0) return "-" + romanNumeral(-n);
    static const int vals[] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
    static const char* syms[] = {"m", "cm", "d", "cd", "c", "xc", "l", "xl", "x", "ix", "v", "iv", "i"};
    std::string out;
    for (int i = 0; i < 13; ++i)
        while (n >= vals[i]) {
            out += syms[i];
            n -= vals[i];
        }
    return out;
}

std::string indefiniteArticle(std::string_view name, bool capitalize) {
    bool an = !name.empty() && std::string_view("aeiouAEIOU").find(name[0]) != std::string_view::npos;
    if (an) return capitalize ? "An " : "an ";
    return capitalize ? "A " : "a ";
}

bool atSentenceStart(std::string_view s) {
    long i = static_cast<long>(s.size()) - 1;
    while (i >= 0 && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n')) --i;
    if (i < 0) return true;
    return s[i] == '.' || s[i] == '?' || s[i] == '!';
}

std::string stripNameMacros(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (static_cast<unsigned char>(s[i]) == kFmtMarker && i + 1 < s.size() &&
            (static_cast<unsigned char>(s[i + 1]) == SelProper ||
             static_cast<unsigned char>(s[i + 1]) == SelImproper)) {
            ++i;
            continue;
        }
        out += s[i];
    }
    return out;
}

std::string faultText(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == kFmtMarker) {
            ++i;
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\t') {
            out += "\\t";
        } else if (c == '"' || c == '\\' || c == '[') {
            out += '\\';
            out += static_cast<char>(c);
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

bool faultArticle(std::string_view raw) {
    if (raw.size() > 1 && static_cast<unsigned char>(raw[0]) == kFmtMarker)
        return static_cast<unsigned char>(raw[1]) == SelImproper;
    if (raw.empty()) return false;
    unsigned char c = static_cast<unsigned char>(raw[0]);
    uint32_t cp = c;
    size_t len = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
    if (len > 1 && raw.size() >= len) {
        cp = c & (0xffu >> (len + 1));
        for (size_t k = 1; k < len; ++k) cp = (cp << 6) | (static_cast<unsigned char>(raw[k]) & 0x3fu);
    }
    return upperRune(cp) != cp;
}

}  // namespace within::vm

namespace within::vm {

namespace {

std::string mapCase(std::string_view s, uint32_t (*fn)(uint32_t)) {
    std::string o;
    o.reserve(s.size());
    for (size_t k = 0; k < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[k]);
        size_t n = c >= 0xf0 ? 4 : c >= 0xe0 ? 3 : c >= 0xc0 ? 2 : 1;
        if (c >= 0x80 && (n == 1 || c >= 0xf8 || k + n > s.size())) {
            o += s[k++];  // no character of its own
            continue;
        }
        if (n == 1) {
            o += static_cast<char>(fn(c));
            ++k;
            continue;
        }
        uint32_t cp = c & (0xffu >> (n + 1));
        bool ok = true;
        for (size_t j = 1; j < n; ++j) {
            unsigned char cc = static_cast<unsigned char>(s[k + j]);
            if ((cc & 0xc0) != 0x80) {
                ok = false;
                break;
            }
            cp = (cp << 6) | (cc & 0x3fu);
        }
        if (!ok) {
            o += s[k++];
            continue;
        }
        uint32_t m = fn(cp);
        if (m < 0x80)
            o += static_cast<char>(m);
        else if (m < 0x800) {
            o += static_cast<char>(0xc0 | m >> 6);
            o += static_cast<char>(0x80 | (m & 0x3f));
        } else if (m < 0x10000) {
            o += static_cast<char>(0xe0 | m >> 12);
            o += static_cast<char>(0x80 | ((m >> 6) & 0x3f));
            o += static_cast<char>(0x80 | (m & 0x3f));
        } else {
            o += static_cast<char>(0xf0 | m >> 18);
            o += static_cast<char>(0x80 | ((m >> 12) & 0x3f));
            o += static_cast<char>(0x80 | ((m >> 6) & 0x3f));
            o += static_cast<char>(0x80 | (m & 0x3f));
        }
        k += n;
    }
    return o;
}

}  // namespace

std::string lowerText(std::string_view s) { return mapCase(s, lowerRune); }
std::string upperText(std::string_view s) { return mapCase(s, upperRune); }

bool wideText(std::string_view s) {
    size_t k = 0;
    for (uint64_t w; k + 8 <= s.size(); k += 8) {
        std::memcpy(&w, s.data() + k, 8);
        if (w & 0x8080808080808080ull) return true;
    }
    for (; k < s.size(); ++k)
        if (static_cast<unsigned char>(s[k]) >= 0x80) return true;
    return false;
}

Rune runeAt(std::string_view s, size_t p) {
    const unsigned char c = static_cast<unsigned char>(s[p]);
    if (c < 0x80) return {c, 1};
    const size_t need = c < 0xc2 || c > 0xf4 ? 0 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
    if (!need || p + need > s.size()) return {0x110000u + c, 1};
    uint32_t cp = c & (0xffu >> (need + 1));
    for (size_t k = 1; k < need; ++k) {
        const unsigned char d = static_cast<unsigned char>(s[p + k]);
        if ((d & 0xc0) != 0x80) return {0x110000u + c, 1};
        cp = cp << 6 | (d & 0x3f);
    }
    return {cp, need};
}

namespace {

// The bytes of `h` at `p` that are `nd` once `fold` took the case away, or 0.
size_t foldedAt(std::string_view h, size_t p, std::string_view nd, uint32_t (*fold)(uint32_t)) {
    if (h.size() < nd.size() || p > h.size() - nd.size()) return 0;
    const size_t from = p;
    for (size_t k = 0; k < nd.size();) {
        if (p >= h.size()) return 0;
        const Rune a = runeAt(h, p), b = runeAt(nd, k);
        if (a.cp != b.cp && fold(a.cp) != fold(b.cp)) return 0;
        p += a.len, k += b.len;
    }
    return p - from;
}

}  // namespace

FoldFinder::FoldFinder(std::string_view h, std::string_view nd)
    : h_(h), nd_(nd), wide_(wideText(h)), wideNd_(wideText(nd)) {
    if (nd.empty()) return;
    lo_ = static_cast<char>(lowerRune(static_cast<unsigned char>(nd[0])));
    up_ = static_cast<char>(upperRune(static_cast<unsigned char>(nd[0])));
}

// Where a match may begin with that letter.
size_t FoldFinder::letter(char c, size_t from) const {
    const size_t end = h_.size() - nd_.size() + 1;
    const void* p = from < end ? std::memchr(h_.data() + from, c, end - from) : nullptr;
    return p ? static_cast<size_t>(static_cast<const char*>(p) - h_.data()) : std::string_view::npos;
}

size_t FoldFinder::next(size_t from, size_t& len) {
    constexpr size_t npos = std::string_view::npos;
    len = nd_.size();
    if (nd_.empty()) return from <= h_.size() ? from : npos;
    if (wide_) {
        for (size_t p = from; p < h_.size(); p += runeAt(h_, p).len)
            if (const size_t n = foldedAt(h_, p, nd_, lowerRune)) {
                len = n;
                return p;
            }
        return npos;
    }
    if (wideNd_ || nd_.size() > h_.size()) return npos;
    if (!looked_ || atLo_ < from) atLo_ = letter(lo_, from);
    if (lo_ == up_)
        atUp_ = npos;
    else if (!looked_ || atUp_ < from)
        atUp_ = letter(up_, from);
    looked_ = true;
    while (atLo_ != npos || atUp_ != npos) {
        const size_t at = std::min(atLo_, atUp_);
        size_t i = 1;
        while (i < nd_.size() && (h_[at + i] == nd_[i] || lowerRune(static_cast<unsigned char>(h_[at + i])) ==
                                                              lowerRune(static_cast<unsigned char>(nd_[i]))))
            ++i;
        if (i == nd_.size()) return at;
        if (at == atLo_)
            atLo_ = letter(lo_, at + 1);
        else
            atUp_ = letter(up_, at + 1);
    }
    return npos;
}

size_t findFold(std::string_view h, std::string_view nd, size_t from, size_t& len) {
    return FoldFinder(h, nd).next(from, len);
}

size_t rfindFold(std::string_view h, std::string_view nd, size_t from) {
    from = std::min(from, h.size());
    if (nd.empty()) return from;
    for (size_t p = from + 1; p-- > 0;)
        if (foldedAt(h, p, nd, upperRune)) return p;
    return std::string_view::npos;
}

int orderFold(std::string_view a, std::string_view b) {
    size_t p = 0, q = 0;
    while (p < a.size() && q < b.size()) {
        const Rune x = runeAt(a, p), y = runeAt(b, q);
        const uint32_t u = upperRune(x.cp), v = upperRune(y.cp);
        if (u != v) return u < v ? -1 : 1;
        p += x.len, q += y.len;
    }
    return p < a.size() ? 1 : q < b.size() ? -1 : 0;
}

bool sameFold(std::string_view a, std::string_view b) { return a.size() == b.size() && !orderFold(a, b); }

std::string likeCase(std::string_view h, size_t at, std::string repl, std::string_view nd) {
    const bool wide = wideText(nd);
    const auto upper = [&](size_t p) {
        const uint32_t c = p < h.size() ? runeAt(h, p).cp : 0;
        return (wide || c < 0x80) && lowerRune(c) != c;
    };
    const uint32_t first = runeAt(nd, 0).cp;
    if (repl.empty() || !upper(at) || lowerRune(first) != first) return repl;
    const size_t n = upper(at + runeAt(h, at).len) ? repl.size() : runeAt(repl, 0).len;
    if (wide) return upperText(std::string_view(repl).substr(0, n)) + repl.substr(n);
    for (size_t k = 0; k < n; ++k)
        if (static_cast<unsigned char>(repl[k]) < 0x80)
            repl[k] = static_cast<char>(upperRune(static_cast<unsigned char>(repl[k])));
    return repl;
}

void textRange(int64_t& start, int64_t& end, int64_t n, bool wide) {
    if (wide && start > 0 && end > 1 && end < start) end = 0;
    if (start <= 0) start += n + 1;
    if (end <= 0) end += n + 1;
    start = start < 1 ? 1 : start > n + 1 ? n + 1 : start;
    end = end < 1 ? 1 : end > n + 1 ? n + 1 : end;
}

}  // namespace within::vm
