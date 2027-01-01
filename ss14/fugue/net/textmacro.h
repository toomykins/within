#pragma once
#include <string>
#include <string_view>

namespace fugue::net {

inline std::string plainText(std::string_view s) {
    std::string o;
    o.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if ((unsigned char)s[i] == 0xff) {
            i++;
            continue;
        }
        o.push_back(s[i]);
    }
    return o;
}

}  // namespace fugue::net
