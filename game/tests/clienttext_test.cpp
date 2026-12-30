// The text a client sends back (an input() answer) and the text an input() default is sent as.
#include <string>

#include "clienttext.h"
#include "core/tests/test.h"

using namespace within;

namespace {

std::string unhex(const char* h) {
    std::string o;
    auto nib = [](char c) { return c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10; };
    for (size_t i = 0; h[i] && h[i + 1]; i += 2) o += char(nib(h[i]) << 4 | nib(h[i + 1]));
    return o;
}

void un(const char* raw, const char* wantHex) {
    std::string got = game::dmUnescapeClientText(raw);
    if (got != unhex(wantHex)) {
        std::printf("  unescape(%s): got %zu bytes, want %s\n", raw, got.size(), wantHex);
        ++wt::failures();
    }
}

}  // namespace

TEST(escapes_are_parsed_out_of_a_clients_text) {
    un("plain text", "706c61696e2074657874");
    un("a\\\\b", "615c62");
    un("a\\\"b", "612262");
    un("a\\'b", "612762");
    un("a\\nb", "610a62");
    un("a\\tb", "610962");
    un("x\\[y", "785b79");
    un("x\\<y", "78266c743b79");
    un("x\\ y", "7879");
    un("x\\;y", "785c3b79");
    un("a\\", "615c");
    un("a\\\\\\", "615c5c");
    un("q \\hex z", "71205c686578207a");
    un("q \\nn z", "71200a6e207a");
    un("q \\these z", "71200968657365207a");
    un("q \\x41 z", "712041207a");
    un("q \\u20ac z", "7120e282ac207a");
    un("q \\ud83d z", "7120eda0bd207a");
    un("q \\U01F600 z", "7120f09f9880207a");
    un("q \\U10FFFF z", "7120207a");
    un("\\x00z", "5c7830307a");
}

TEST(text_macros_become_a_marker_and_a_selector) {
    un("a\\b", "61ff17");
    un("x\\b y", "78ff1779");
    un("q \\b x \\b z", "7120ff1778ff17207a");
    un("q \\b3 z", "71205c6233207a");
    un("q \\the z", "7120ff087a");
    un("q \\the.z", "71200968652e7a");
    un("q \\he.z", "7120ff0a2e7a");
    un("q \\her z", "7120ff207a");
    un("q \\Him z", "71205c48696d207a");
    un("q \\red x \\blue y \\blue z", "7120ff1f78ff212079ff1e207a");
    un("q \\green\\green z", "7120ffff1e207a");
    un("q \\f z", "71ff1d207a");
    un("\\c", "ff1c");
    un("q \\c z", "7120ff1e207a");
    un("q \\icon z", "7120207a");
    un("q \\... z", "7120ff12207a");
}

TEST(a_default_is_sent_escaped_with_each_macro_as_its_word) {
    CHECK_EQ(game::dmEscapeDefault("x\xff\x17qy\xff\x17 z"), std::string("x\\bold qy \\bold z"));
    CHECK_EQ(game::dmEscapeDefault("x\xff\x17q\xff\x17q\xff\x17q z"), std::string("x\\bold q \\boldq\\bold q z"));
    CHECK_EQ(game::dmEscapeDefault("x\xff\x1fq\xff\x1e y"), std::string("x\\red q \\red y"));
    CHECK_EQ(game::dmEscapeDefault("x\xff q\xff\x1e\xff z"), std::string("x\\green q \\green\\green z"));
    CHECK_EQ(game::dmEscapeDefault("q\xff\x12 \xff\x1c(255,0,10)q\xff\x1e z"),
             std::string("q\\... \\color(255,0,10)q \\color z"));
    CHECK_EQ(game::dmEscapeDefault("TMc\xff\x1dq\xff\x1d \xff((byond://x)q\xff) z"),
             std::string("TMc \\fontq \\font \\link(byond://x)q \\link z"));
    CHECK_EQ(game::dmEscapeDefault("\xff\x16q x"), std::string("\\improper q x"));
    CHECK_EQ(game::dmEscapeDefault("\\ \" ' [ ] q\nq\tq"), std::string("\\\\ \\\" ' \\[ ] q\\nq\\tq"));
    CHECK_EQ(game::dmEscapeDefault("plain"), std::string("plain"));
}

TEST_MAIN
