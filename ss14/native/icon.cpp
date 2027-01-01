#include "icon.h"

#include <png.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

#include "render/ddmi.h"
#include "render/dmi.h"

namespace bridge {
namespace {
using fugue::assets::Icon;
using fugue::assets::IconState;

enum class Composed { Done, Waiting, Refused };
constexpr int64_t kMaxPixels = 64 * 1024 * 1024;

struct Png {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
    std::string text;  // the Description chunk
};

[[noreturn]] void onError(png_structp p, png_const_charp) { png_longjmp(p, 1); }
void onWarning(png_structp, png_const_charp) {}

struct Input {
    const Data* data;
    size_t at;
};
void readBytes(png_structp p, png_bytep out, size_t n) {
    auto* in = static_cast<Input*>(png_get_io_ptr(p));
    if (n > in->data->size() - in->at) png_error(p, "short");
    std::copy_n(in->data->data() + in->at, n, out);
    in->at += n;
}

bool decodePng(const Data& data, Png& out) {
    png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, onError, onWarning);
    png_infop info = p ? png_create_info_struct(p) : nullptr;
    std::vector<png_bytep> rows;
    Input in{&data, 0};
    if (!info || setjmp(png_jmpbuf(p))) {
        png_destroy_read_struct(&p, &info, nullptr);
        return false;
    }
    png_set_read_fn(p, &in, readBytes);
    png_read_info(p, info);
    out.w = int(png_get_image_width(p, info));
    out.h = int(png_get_image_height(p, info));
    if (int64_t(out.w) * out.h > kMaxPixels) png_error(p, "size");
    png_set_expand(p);
    png_set_strip_16(p);
    png_set_gray_to_rgb(p);
    png_set_filler(p, 0xff, PNG_FILLER_AFTER);
    png_set_interlace_handling(p);
    png_read_update_info(p, info);
    if (png_get_rowbytes(p, info) != size_t(out.w) * 4) png_error(p, "format");
    out.px.resize(size_t(out.w) * size_t(out.h) * 4);
    rows.resize(size_t(out.h));
    for (size_t y = 0; y < rows.size(); y++) rows[y] = out.px.data() + y * size_t(out.w) * 4;
    png_read_image(p, rows.data());
    png_read_end(p, info);
    png_textp text = nullptr;
    const int texts = png_get_text(p, info, &text, nullptr);
    for (int i = 0; i < texts; i++)
        if (std::string_view(text[i].key) == "Description") out.text = text[i].text;
    png_destroy_read_struct(&p, &info, nullptr);
    return true;
}

bool encodePng(Png& in, Data& out) {
    png_structp p = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, onError, onWarning);
    png_infop info = p ? png_create_info_struct(p) : nullptr;
    std::string key = "Description";
    if (!info || setjmp(png_jmpbuf(p))) {
        png_destroy_write_struct(&p, &info);
        return false;
    }
    out.clear();
    png_set_write_fn(
        p, &out,
        [](png_structp q, png_bytep d, size_t n) {
            auto* to = static_cast<Data*>(png_get_io_ptr(q));
            to->insert(to->end(), d, d + n);
        },
        nullptr);
    png_set_compression_level(p, 1);
    png_set_IHDR(p, info, uint32_t(in.w), uint32_t(in.h), 8, PNG_COLOR_TYPE_RGBA, PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    if (!in.text.empty()) {
        png_text text{};
        text.compression = PNG_TEXT_COMPRESSION_zTXt;
        text.key = key.data();
        text.text = in.text.data();
        text.text_length = in.text.size();
        png_set_text(p, info, &text, 1);
    }
    png_write_info(p, info);
    for (int y = 0; y < in.h; y++) png_write_row(p, in.px.data() + size_t(y) * size_t(in.w) * 4);
    png_write_end(p, info);
    png_destroy_write_struct(&p, &info);
    return true;
}

std::string_view trim(std::string_view s) {
    const size_t a = s.find_first_not_of(" \t\r"), z = s.find_last_not_of(" \t\r");
    return a == s.npos ? std::string_view() : s.substr(a, z - a + 1);
}

std::string unquote(std::string_view s) {
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size()) i++;
        out += s[i];
    }
    return out;
}

std::string quote(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + '"';
}

bool parseIcon(const Data& data, Icon& icon) {
    if (data.size() < 8 || png_sig_cmp(data.data(), 0, 8) != 0) {
        auto r = fugue::assets::parseIcon(data.data(), data.size(), kMaxPixels);
        if (r.icon) icon = std::move(*r.icon);
        return r.icon != nullptr;
    }
    Png png;
    if (!decodePng(data, png)) return false;
    int64_t cells = 0;
    for (std::string_view rest = png.text; !rest.empty();) {
        const size_t end = rest.find('\n');
        const std::string_view line = rest.substr(0, end);
        rest = end == rest.npos ? std::string_view() : rest.substr(end + 1);
        const size_t eq = line.find('=');
        if (line.starts_with('#') || eq == line.npos) continue;
        const std::string_view name = trim(line.substr(0, eq));
        const std::string value(trim(line.substr(eq + 1)));
        const long number = std::strtol(value.c_str(), nullptr, 10);
        if (name == "width") icon.width = int(number);
        if (name == "height") icon.height = int(number);
        if (name == "state") icon.states.emplace_back().name = unquote(value);
        if (icon.states.empty()) continue;
        IconState& s = icon.states.back();
        if (name == "dirs") s.dirs = number;
        if (name == "frames") s.frames = number;
        if (name == "movement") s.movement = number != 0;
        if (name == "rewind") s.rewind = number != 0;
        if (name == "loop") s.loop = number;
        if (name == "delay") {
            s.hasDelays = true;
            const char* at = value.c_str();
            for (char* next = nullptr;; at = next + 1) {
                s.delays.push_back(std::strtod(at, &next));
                if (*next != ',') break;
            }
        }
    }
    if (icon.states.empty()) {
        icon.plainImage = true;
        icon.width = png.w;
        icon.height = png.h;
        icon.states.emplace_back();
    }
    if (icon.width == 0 && icon.height == 0) icon.width = icon.height = 32;
    if (icon.width <= 0 || icon.height <= 0 || icon.width > png.w) return false;
    icon.sheetCols = png.w / icon.width;
    for (IconState& s : icon.states) {
        if ((s.dirs != 1 && s.dirs != 4 && s.dirs != 8) || s.frames < 1 || s.frames > 65536) return false;
        s.firstCell = cells;
        cells += s.dirs * s.frames;
    }
    if (cells > int64_t(icon.sheetCols) * (png.h / icon.height)) return false;
    icon.sheet = {png.w, png.h, std::move(png.px)};
    return true;
}

std::string number(double v) {
    char s[32];
    std::snprintf(s, sizeof s, "%.7g", v);
    return s;
}

bool writeDmi(const Icon& icon, Data& out) {
    if (icon.width <= 0 || icon.height <= 0 || icon.states.empty()) return false;
    int64_t cells = 0;
    for (const IconState& s : icon.states) cells += s.dirs * s.frames;
    int64_t cols = 1;
    while (cols * cols < cells) cols++;
    const int64_t rows = (cells + cols - 1) / cols;
    if (cols * icon.width * rows * icon.height > kMaxPixels) return false;
    Png png;
    png.w = int(cols * icon.width);
    png.h = int(rows * icon.height);
    png.px.resize(size_t(png.w) * size_t(png.h) * 4);
    png.text = "# BEGIN DMI\nversion = 4.0\n\twidth = " + std::to_string(icon.width) +
               "\n\theight = " + std::to_string(icon.height) + "\n";
    int64_t cell = 0;
    std::vector<uint8_t> px;
    for (const IconState& s : icon.states) {
        png.text += "state = " + quote(s.name) + "\n\tdirs = " + std::to_string(s.dirs) +
                    "\n\tframes = " + std::to_string(s.frames) + "\n";
        if (s.hasDelays && !s.delays.empty()) {
            png.text += "\tdelay = ";
            for (int64_t f = 0; f < s.frames; f++)
                png.text += (f ? "," : "") + number(size_t(f) < s.delays.size() ? s.delays[size_t(f)] : 1);
            png.text += '\n';
        }
        if (s.loop != 0) png.text += "\tloop = " + std::to_string(s.loop) + "\n";
        if (s.rewind) png.text += "\trewind = 1\n";
        if (s.movement) png.text += "\tmovement = 1\n";
        for (int64_t f = 0; f < s.frames; f++)
            for (int64_t d = 0; d < s.dirs; d++, cell++) {
                if (!icon.frame(s, d, f, px)) return false;
                const size_t left = size_t(cell % cols) * size_t(icon.width) * 4;
                const size_t top = size_t(cell / cols) * size_t(icon.height);
                const size_t row = size_t(icon.width) * 4;
                for (size_t y = 0; y < size_t(icon.height); y++)
                    std::copy_n(px.data() + y * row, row, png.px.data() + (top + y) * size_t(png.w) * 4 + left);
            }
    }
    png.text += "# END DMI\n";
    return encodePng(png, out);
}

Composed load(const Data& data, const ReadIcon& read, Icon& out, int depth) {
    if (!isRecipe(data)) return parseIcon(data, out) ? Composed::Done : Composed::Refused;
    fugue::assets::DdmiRecipe recipe;
    std::string err;
    if (depth > 16 || !fugue::assets::parseDdmi(data.data(), data.size(), recipe, &err)) return Composed::Refused;
    std::vector<Icon> inputs(recipe.refs.size());
    for (size_t i = 0; i < inputs.size(); i++) {
        if (fugue::assets::ddmiRefIsEmptyIcon(recipe.refs[i])) continue;
        Data part;
        if (!read(recipe.refs[i].ordinal, part)) return Composed::Waiting;
        if (const Composed r = load(part, read, inputs[i], depth + 1); r != Composed::Done) return r;
    }
    fugue::assets::DdmiEvaluation run(recipe, std::move(inputs));
    using Clock = fugue::assets::DdmiEvaluation::Clock;
    if (!run.step(Clock::now() + std::chrono::seconds(2))) return Composed::Refused;
    const fugue::assets::DdmiResult result = run.takeResult();
    if (!result.icon()) return Composed::Refused;
    out = *result.icon();
    return Composed::Done;
}
}  // namespace

bool isOtherPicture(const Data& data) {
    const std::string_view head(reinterpret_cast<const char*>(data.data()), std::min<size_t>(data.size(), 8));
    return head.starts_with("GIF8") || head.starts_with("\xff\xd8\xff") || head.starts_with("BM");
}

bool pictureAsDmi(const Data& picture, Data& png) {
    constexpr int64_t kMaxSheet = 16 * 1024 * 1024;  // pixels
    Icon icon;
    if (!parseIcon(picture, icon)) return false;
    // A long animation keeps every k-th frame, shown for as long as those it stands for.
    IconState& s = icon.states.front();
    const int64_t frames = s.frames, k = (int64_t(icon.width) * icon.height * frames + kMaxSheet - 1) / kMaxSheet;
    if (icon.states.size() == 1 && s.dirs == 1 && icon.sheetCols == 1 && k > 1) {
        const size_t bytes = size_t(icon.width) * size_t(icon.height) * 4;
        std::vector<double> delays;
        int64_t kept = 0;
        for (int64_t f = 0; f < frames; f += k, kept++) {
            double shown = 0;
            for (int64_t i = f; i < std::min(f + k, frames); i++)
                shown += size_t(i) < s.delays.size() ? s.delays[size_t(i)] : 1;
            delays.push_back(shown);
            if (kept != f)
                std::copy_n(icon.sheet.px.data() + size_t(f) * bytes, bytes,
                            icon.sheet.px.data() + size_t(kept) * bytes);
        }
        s.frames = kept;
        s.delays = std::move(delays);
        s.hasDelays = true;
    }
    return writeDmi(icon, png);
}

bool isRecipe(const Data& data) { return fugue::assets::isDdmi(data.data(), data.size()); }

bool composedIcon(const Data& recipe, const ReadIcon& read, Data& png) {
    Icon icon;
    const Composed r = load(recipe, read, icon, 0);
    if (r == Composed::Waiting) return false;
    if (r == Composed::Done && writeDmi(icon, png)) return true;
    Icon empty;
    empty.width = empty.height = empty.sheet.w = empty.sheet.h = 32;
    empty.sheet.px.resize(32 * 32 * 4);
    empty.states.emplace_back();
    return writeDmi(empty, png);
}

bool firstPicture(const Data& data, Data& png) {
    if (data.size() < 8 || png_sig_cmp(data.data(), 0, 8) != 0) return false;
    Icon icon;
    if (!parseIcon(data, icon) || icon.plainImage) return false;
    const IconState& s = icon.states.front();
    if (icon.states.size() == 1 && s.dirs * s.frames == 1) return false;
    Png one{icon.width, icon.height, {}, {}};
    return icon.frame(s, 0, 0, one.px) && encodePng(one, png);
}

bool cellSize(const Data& data, int& w, int& h) {
    if (data.size() < 8 || png_sig_cmp(data.data(), 0, 8) != 0) return false;
    png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, onError, onWarning);
    png_infop info = p ? png_create_info_struct(p) : nullptr;
    Input in{&data, 0};
    if (!info || setjmp(png_jmpbuf(p))) {
        png_destroy_read_struct(&p, &info, nullptr);
        return false;
    }
    png_set_read_fn(p, &in, readBytes);
    png_read_info(p, info);
    w = int(png_get_image_width(p, info));
    h = int(png_get_image_height(p, info));
    png_textp text = nullptr;
    const int texts = png_get_text(p, info, &text, nullptr);
    for (int i = 0; i < texts; i++) {
        if (std::strcmp(text[i].key, "Description") != 0) continue;
        w = h = 32;
        if (const char* at = std::strstr(text[i].text, "width = ")) w = std::atoi(at + 8);
        if (const char* at = std::strstr(text[i].text, "height = ")) h = std::atoi(at + 9);
    }
    png_destroy_read_struct(&p, &info, nullptr);
    return w > 0 && h > 0;
}
}  // namespace bridge
