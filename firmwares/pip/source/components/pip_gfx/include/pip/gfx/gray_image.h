#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "pip/gfx/canvas.h"

// Pictures in 256 grays, before they're dithered to what the panel shows:
// book covers decoded on Pip (plan §4.4), kept on the card as .g8 files. The
// phone page's pictures arrive already dithered (picture.h).
namespace pip::gfx {

struct GrayImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels;  // rows top to bottom, 0 black to 255 white
    bool empty() const { return width <= 0 || height <= 0; }
};

// Gray pixels kept somewhere else (a cache slot, a loaded file).
struct GrayView {
    const uint8_t *pixels = nullptr;
    int width = 0;
    int height = 0;
    bool empty() const { return pixels == nullptr || width <= 0 || height <= 0; }
};
inline GrayView view_of(const GrayImage &image)
{
    return {image.pixels.data(), image.width, image.height};
}

struct Size {
    int w = 0;
    int h = 0;
};
// The largest size of the same shape inside box_w × box_h: at least 1 × 1.
Size fit_size(int width, int height, int box_w, int box_h);

// The picture at width × height: each pixel the average of what it covers
// when shrinking, interpolated when growing.
GrayImage resample(const GrayView &image, int width, int height);

enum class Tones : uint8_t {
    Four,  // the panel's four grays (Floyd–Steinberg): a gray4 refresh
    Two,   // black and white (Atkinson, which keeps small pictures crisp): survives a mono refresh
};
// Draws the picture fitted inside `box` and centered, dithered to `tones`.
// Returns where it went.
Rect draw_gray(Canvas &canvas, const GrayView &image, const Rect &box, Tones tones);

// The .g8 file: "PIPG", version 1, three zero bytes, width and height as
// little-endian u16, four zero bytes, then width × height bytes of grays.
inline constexpr size_t kGrayHeaderBytes = 16;
inline constexpr int kMaxGraySide = 4096;
std::string gray_to_bytes(const GrayImage &image);
// The header alone: false unless it's version 1 with a sensible size.
bool parse_gray_header(const uint8_t *data, size_t size, int &width, int &height);
bool gray_from_bytes(std::string_view bytes, GrayImage &image);

}  // namespace pip::gfx
