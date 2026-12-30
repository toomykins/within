// DM number and text rendering, free of any interpreter state.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace within::vm {

// Template markers: 0xFF then a selector byte.
inline constexpr unsigned char kFmtMarker = 0xff;
enum Sel : unsigned char {
    SelPlainFinal = 0x01,
    SelPlainMid = 0x02,
    SelName = 0x03,
    SelOrdinal = 0x05,
    SelArtIndef = 0x06,
    SelArtIndefUp = 0x07,
    SelArtDef = 0x08,
    SelArtDefUp = 0x09,
    SelHe = 0x0a,
    SelHeUp = 0x0b,
    SelHis = 0x0c,
    SelHisUp = 0x0d,
    SelHers = 0x0e,
    SelHersUp = 0x0f,
    SelHim = 0x10,
    SelHimself = 0x11,
    SelPlural = 0x14,
    SelProper = 0x15,
    SelImproper = 0x16,
    SelRef = 0x2a,
    SelIcon = 0x2b,
    SelRoman = 0x2c,
    SelRomanUp = 0x2d,
    SelKeepFirst = 0x12,
    SelKeepLast = 0x29,
};

// C's %.6g, with exact integers up to 2^24 printed in full (inf, -nan spelled as printf does).
std::string formatNum(float f);

std::string ordinalSuffix(long n);
std::string romanNumeral(long n);
// The word of a pronoun macro (SelHe .. SelHimself) for a `gender` value; anything unknown is neuter.
std::string pronoun(std::string_view gender, unsigned char sel);
// num2text()'s %.<digits>g, which unlike an embedded number shortens a big whole number to an exponent.
std::string formatDigits(float f, int digits);
std::string indefiniteArticle(std::string_view name, bool capitalize);
bool atSentenceStart(std::string_view s);

// lowertext() and uppertext(), and for one code point (casemap.cpp).
std::string lowerText(std::string_view s);
std::string upperText(std::string_view s);
uint32_t lowerRune(uint32_t cp);
uint32_t upperRune(uint32_t cp);

// Drops \proper and \improper, which an interpolated value does not carry.
std::string stripNameMacros(std::string_view s);
// Fault-message text: macros dropped, \n \t " \ escaped.
std::string faultText(std::string_view s);
bool faultArticle(std::string_view raw);

bool wideText(std::string_view s);  // holds a byte past ASCII

struct Rune {
    uint32_t cp;  // 0x110000 + the byte for one that starts no character
    size_t len;
};
Rune runeAt(std::string_view s, size_t p);
// Where `nd` is in `h` in any case, from a byte on: findtext() and findlasttext() match in any case, the
// first going by lower case and the second by upper case. `len` is what the match covers.
size_t findFold(std::string_view h, std::string_view nd, size_t from, size_t& len);
// The same for one match after another: what was read of the text on the way to a match is not read again.
class FoldFinder {
public:
    FoldFinder(std::string_view h, std::string_view nd);
    size_t next(size_t from, size_t& len);  // `from` never goes back

private:
    size_t letter(char c, size_t from) const;
    std::string_view h_, nd_;
    bool wide_, wideNd_;
    char lo_ = 0, up_ = 0;
    size_t atLo_ = 0, atUp_ = 0;  // the first of each at or after the last place asked for, once `looked_`
    bool looked_ = false;
};
size_t rfindFold(std::string_view h, std::string_view nd, size_t from);
// sorttext() and cmptext() compare in upper case.
int orderFold(std::string_view a, std::string_view b);
bool sameFold(std::string_view a, std::string_view b);
// replacetext(): the replacement takes a capital, or all capitals, from the text at the match and the character after.
// Not when `nd`, the text searched for, starts with one; a letter past ASCII has a case only when `nd` has such letters.
std::string likeCase(std::string_view h, size_t at, std::string repl, std::string_view nd);

// The Start and End arguments of a text function as positions 1..n+1, 0 and below counting from the end.
void textRange(int64_t& start, int64_t& end, int64_t n, bool wide);

}  // namespace within::vm
