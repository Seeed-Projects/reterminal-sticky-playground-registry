#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "pip/gfx/canvas.h"

// Pictures for the Images tool and sleep screens (plan §4.5). The phone page
// converts a photo in the browser (crop, gray, dither to four levels) and
// sends a .p2b file, so Pip never decodes JPEG or PNG:
//
//   bytes 0-3   "PIP2"
//   byte  4     version, 1
//   bytes 5-7   0
//   bytes 8-9   width, little-endian: 800 or 480
//   bytes 10-11 height: 480 or 800 (a whole screen, either way up)
//   bytes 12-15 0
//   then width × height / 4 bytes of 2-bit pixels in Canvas layout: rows top
//   to bottom, four pixels a byte, the leftmost in the top bits, 0 black to
//   3 white.
namespace pip::gfx {

inline constexpr size_t kPictureHeaderBytes = 16;
inline constexpr size_t kPictureFileBytes = kPictureHeaderBytes + kGrayFrameBytes;  // 96,016

struct PictureInfo {
    int width = 0;
    int height = 0;
    bool portrait() const { return height > width; }
};

// Reads a header: false unless it's version 1 of a whole-screen picture.
bool parse_picture_header(const uint8_t *data, size_t size, PictureInfo &info);
void write_picture_header(const PictureInfo &info, uint8_t *out);

// The name a picture from the phone page is kept under: the browser's file
// name without its folders or extension, in ASCII letters, digits, spaces,
// '-', '_', '(' and ')' (anything else a '_', runs of them one), trimmed, at
// most 48 bytes, then ".p2b". "picture.p2b" when nothing is left.
std::string picture_name(std::string_view name);
// A name picture_name() could have made (for the page's other requests).
bool is_picture_name(std::string_view name);

// Draws `source`'s `from` area shrunk by `factor` at (x, y): each factor ×
// factor block becomes the nearest of the four grays to its average.
void draw_shrunk(Canvas &target, const Canvas &source, const Rect &from, int factor, int x, int y);

}  // namespace pip::gfx
