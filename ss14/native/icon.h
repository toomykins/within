// Composed icons.
#pragma once
#include <cstdint>
#include <functional>
#include <vector>

namespace bridge {
using Data = std::vector<uint8_t>;
// Reads the resource at a place in the server's resource list. false: it has not arrived.
using ReadIcon = std::function<bool(uint32_t ordinal, Data& out)>;

bool isRecipe(const Data& data);
// false: a part has not arrived.
bool composedIcon(const Data& recipe, const ReadIcon& read, Data& png);

bool isOtherPicture(const Data& data);
bool pictureAsDmi(const Data& picture, Data& png);

// An icon as a web page gets it: the first picture of the first state. false: the file has only one, or is no icon.
bool firstPicture(const Data& icon, Data& png);

// The size of one picture of a PNG icon, without decoding any.
bool cellSize(const Data& data, int& w, int& h);
}  // namespace bridge
