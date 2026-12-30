#include "jpeg.h"
#include "vm/icon.h"

#include <csetjmp>
#include <cstdio>
#include <jpeglib.h>

namespace within::jpeg {
using vm::icon::Cell;
namespace {
struct Decoder {
    jpeg_decompress_struct image{};
    jpeg_error_mgr errors{};
    std::jmp_buf failed{};
    std::shared_ptr<Cell> cell;
    std::vector<uint8_t> row;

    ~Decoder() { jpeg_destroy_decompress(&image); }
};

// The error handler returns across C frames. Keep all owned storage in the caller.
bool decode(Decoder& d, std::span<const uint8_t> bytes) {
    auto* c = &d.image;
    c->err = jpeg_std_error(&d.errors);
    c->client_data = &d;
    c->err->output_message = [](j_common_ptr) {};
    c->err->error_exit = [](j_common_ptr p) { std::longjmp(static_cast<Decoder*>(p->client_data)->failed, 1); };
    if (setjmp(d.failed)) return false;
    jpeg_create_decompress(c);
    jpeg_mem_src(c, bytes.data(), bytes.size());
    if (jpeg_read_header(c, TRUE) != JPEG_HEADER_OK) return false;
    if (c->image_width > 8192 || c->image_height > 8192) return false;
    c->out_color_space = JCS_RGB;
    if (!jpeg_start_decompress(c) || c->output_components != 3) return false;
    d.cell = std::make_shared<Cell>(int(c->output_width), int(c->output_height));
    d.row.resize(3 * c->output_width);
    auto* pixels = d.cell->pixels().data();
    while (c->output_scanline < c->output_height) {
        auto* pixel = pixels + 4 * c->output_scanline * c->output_width;
        JSAMPROW row = d.row.data();
        if (jpeg_read_scanlines(c, &row, 1) != 1) return false;
        for (size_t x = 0; x < c->output_width; ++x) {
            *pixel++ = row[3 * x];
            *pixel++ = row[3 * x + 1];
            *pixel++ = row[3 * x + 2];
            *pixel++ = 255;
        }
    }
    return jpeg_finish_decompress(c);
}
}  // namespace

void install() {
    vm::icon::decodeJpeg = [](std::span<const uint8_t> bytes) -> vm::icon::CellPtr {
        Decoder decoder;
        if (!decode(decoder, bytes)) return {};
        return std::move(decoder.cell);
    };
}
}  // namespace within::jpeg
