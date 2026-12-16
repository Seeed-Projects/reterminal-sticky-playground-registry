#pragma once

#include <cstddef>
#include <cstdint>

#include "pip/gfx/gray_image.h"

// JPEG pictures (book covers) into grays. On the device the decoder is the
// ESP32-S3 ROM's TJpgDec (jpeg_rom.cpp), so no JPEG code is linked in; it
// takes baseline JPEGs in color (YCbCr, 4:4:4, 4:2:2 or 4:2:0) and can reduce
// them by 1/2, 1/4 or 1/8 as it decodes (1/8 skips most of the work). The
// host uses libjpeg (jpeg_libjpeg.cpp) and is offered only what the ROM takes,
// so tests see what Pip would.
namespace pip::books {

enum class JpegResult : uint8_t { Ok, NotJpeg, Unsupported, Damaged, TooBig, NoMemory };

const char *jpeg_result_name(JpegResult result);

struct JpegHeader {
    int width = 0;
    int height = 0;
    bool supported = false;  // a kind the ROM decoder takes
};

// The frame header, without decoding. False when it isn't a JPEG or the
// header is damaged.
bool read_jpeg_header(const uint8_t *data, size_t size, JpegHeader &header);

// Past this many decoded pixels a picture is TooBig (they're kept in PSRAM).
inline constexpr size_t kMaxJpegPixels = 2'500'000;

// Decodes to grays, reduced as far as it can be while staying at least
// min_w × min_h (so what follows only shrinks it), or whole when it's smaller.
JpegResult decode_jpeg(const uint8_t *data, size_t size, int min_w, int min_h, gfx::GrayImage &out);

// The platform's decoder, reduced by 1 << scale (0-3): jpeg_rom.cpp or
// jpeg_libjpeg.cpp. Called by decode_jpeg() with a supported header.
JpegResult decode_jpeg_scaled(const uint8_t *data, size_t size, int scale, gfx::GrayImage &out);
// False on a host built without libjpeg (covers are then Unsupported).
bool jpeg_decoder_present();

}  // namespace pip::books
