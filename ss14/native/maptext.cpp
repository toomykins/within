#include "maptext.h"

#include <algorithm>
#include <string_view>

namespace bridge {
namespace {
// That client draws every maptext in Noto Sans at 8 points. How far each character from ' ' to '~' moves, in hexadecimal.
constexpr std::string_view kAdvance =
    "34576983446634356666666666336666A777866884376A886876686A666454646675764773363A76774547586554646";
static_assert(kAdvance.size() == '~' - ' ' + 1);
constexpr int kOther = 6, kLine = 15;

int advance(unsigned char c) {
    if (c < ' ' || c > '~') return c >= 0x80 && c < 0xc0 ? 0 : kOther;  // the first byte of a character counts for it
    const char h = kAdvance[c - ' '];
    return h <= '9' ? h - '0' : h - 'A' + 10;
}

// The text of the page: tags out, a <br> as a new line, an entity as one character.
std::string shown(const std::string& html) {
    std::string out;
    for (size_t i = 0; i < html.size(); i++) {
        if (html[i] == '<') {
            const size_t end = html.find('>', i);
            if (end == html.npos) break;
            if (i + 2 < html.size() && (html[i + 1] | 32) == 'b' && (html[i + 2] | 32) == 'r') out += '\n';
            i = end;
        } else if (html[i] == '&') {
            const size_t end = html.find(';', i);
            const bool entity = end != html.npos && end - i <= 8;
            out += entity ? (html.compare(i, 6, "&nbsp;") ? 'o' : ' ') : '&';
            if (entity) i = end;
        } else {
            out += html[i];
        }
    }
    return out;
}
}  // namespace

std::pair<int, int> textSize(const std::string& html, int width) {
    const std::string text = shown(html);
    if (width <= 0) width = 1 << 20;
    int lines = 1, x = 0, word = 0, widest = 0;
    for (const char ch : text) {
        if (ch == '\n') {
            lines++;
            x = word = 0;
            continue;
        }
        const int step = advance(static_cast<unsigned char>(ch));
        word = ch == ' ' || ch == '-' ? 0 : word + step;
        x += step;
        if (x > width && ch != ' ') {
            lines++;
            if (word >= x || word > width) word = step;  // one word too long for a line is cut
            x = word ? word : step;
        }
        widest = std::max(widest, std::min(x, width));
    }
    return {widest, lines * kLine};
}
}  // namespace bridge
