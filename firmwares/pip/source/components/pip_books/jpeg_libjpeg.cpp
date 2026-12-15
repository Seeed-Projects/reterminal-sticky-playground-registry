// The host's JPEG decoder: libjpeg (libjpeg-turbo), behind the interface the
// device fills with the ESP32-S3 ROM's TJpgDec (jpeg_rom.cpp). decode_jpeg()
// offers it only what the ROM takes. Without libjpeg (PIP_HAVE_LIBJPEG unset)
// the host has no covers.
#include "pip/books/jpeg.h"

#ifdef PIP_HAVE_LIBJPEG

#include <csetjmp>
#include <cstdio>

#include <jpeglib.h>

// libjpeg reports errors by longjmp; nothing here needs its destructor run
// between setjmp and the jump.
#pragma GCC diagnostic ignored "-Wclobbered"

namespace pip::books {
namespace {

struct Errors {
    jpeg_error_mgr manager;
    jmp_buf jump;
};

void on_error(j_common_ptr info)
{
    std::longjmp(reinterpret_cast<Errors *>(info->err)->jump, 1);
}

// Quiet, but counted: a picture cut short is only a warning to libjpeg (it
// fills in gray), where the ROM's decoder stops. Both call it damaged.
void on_message(j_common_ptr info, int level)
{
    if (level < 0) {
        ++info->err->num_warnings;
    }
}

}  // namespace

bool jpeg_decoder_present()
{
    return true;
}

JpegResult decode_jpeg_scaled(const uint8_t *data, size_t size, int scale, gfx::GrayImage &out)
{
    out = gfx::GrayImage{};
    jpeg_decompress_struct info;
    Errors errors;
    info.err = jpeg_std_error(&errors.manager);
    errors.manager.error_exit = on_error;
    errors.manager.emit_message = on_message;
    if (setjmp(errors.jump) != 0) {
        jpeg_destroy_decompress(&info);
        out = gfx::GrayImage{};
        return JpegResult::Damaged;
    }
    jpeg_create_decompress(&info);
    jpeg_mem_src(&info, data, static_cast<unsigned long>(size));
    jpeg_read_header(&info, TRUE);
    info.scale_num = 1;
    info.scale_denom = 1u << scale;
    info.out_color_space = JCS_GRAYSCALE;
    jpeg_start_decompress(&info);
    out.width = static_cast<int>(info.output_width);
    out.height = static_cast<int>(info.output_height);
    out.pixels.resize(static_cast<size_t>(out.width) * out.height);
    while (info.output_scanline < info.output_height) {
        JSAMPROW row = out.pixels.data() + static_cast<size_t>(info.output_scanline) * out.width;
        jpeg_read_scanlines(&info, &row, 1);
    }
    jpeg_finish_decompress(&info);
    const bool warned = errors.manager.num_warnings > 0;
    jpeg_destroy_decompress(&info);
    if (warned) {
        out = gfx::GrayImage{};
        return JpegResult::Damaged;
    }
    return JpegResult::Ok;
}

}  // namespace pip::books

#else

namespace pip::books {

bool jpeg_decoder_present()
{
    return false;
}

JpegResult decode_jpeg_scaled(const uint8_t *, size_t, int, gfx::GrayImage &out)
{
    out = gfx::GrayImage{};
    return JpegResult::Unsupported;
}

}  // namespace pip::books

#endif
