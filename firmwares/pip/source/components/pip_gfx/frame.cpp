#include "pip/gfx/frame.h"

#include <cstring>

#include "pip/gfx/canvas.h"

namespace pip::gfx {
namespace {

// Per-byte lookup tables, built at compile time. A source byte holds four
// 2-bit pixels, leftmost in the top bits.
struct Tables {
    uint8_t reversed[256];     // the four pixels in reverse order
    uint8_t mono_nibble[256];  // bit p = pixel p is Light or White (reverse order once packed high-first)
    uint8_t mono_ahead[256];   // bit 3 - p = pixel p is Light or White (in order once packed high-first)
};

constexpr Tables make_tables()
{
    Tables tables{};
    for (int byte = 0; byte < 256; ++byte) {
        tables.reversed[byte] = static_cast<uint8_t>(((byte & 0x03) << 6) | ((byte & 0x0C) << 2) |
                                                     ((byte & 0x30) >> 2) | ((byte & 0xC0) >> 6));
        uint8_t nibble = 0;
        for (int pixel = 0; pixel < 4; ++pixel) {
            const int gray = (byte >> (6 - 2 * pixel)) & 0x3;
            if (gray >= 2) {
                nibble = static_cast<uint8_t>(nibble | (1 << pixel));
            }
        }
        tables.mono_nibble[byte] = nibble;
        uint8_t ahead = 0;
        for (int pixel = 0; pixel < 4; ++pixel) {
            if ((nibble >> pixel) & 1) {
                ahead = static_cast<uint8_t>(ahead | (0x8 >> pixel));
            }
        }
        tables.mono_ahead[byte] = ahead;
    }
    return tables;
}

constexpr Tables kTables = make_tables();

}  // namespace

void rotate180_2bpp(const uint8_t *src, uint8_t *dst, size_t bytes)
{
    for (size_t i = 0; i < bytes; ++i) {
        dst[bytes - 1 - i] = kTables.reversed[src[i]];
    }
}

void rotate180_to_mono(const uint8_t *src, uint8_t *dst, size_t pixel_count)
{
    // Output byte k holds output pixels 8k..8k+7, which are input pixels
    // N-1-8k down to N-8-8k: the two input bytes b1 and b1-1, each reversed.
    const size_t src_bytes = pixel_count / 4;
    for (size_t k = 0; k < pixel_count / 8; ++k) {
        const size_t b1 = src_bytes - 1 - 2 * k;
        dst[k] = static_cast<uint8_t>((kTables.mono_nibble[src[b1]] << 4) | kTables.mono_nibble[src[b1 - 1]]);
    }
}

const char *turn_name(Turn turn)
{
    switch (turn) {
    case Turn::Landscape:
        return "landscape";
    case Turn::LandscapeFlipped:
        return "landscape flipped";
    case Turn::PortraitClockwise:
        return "portrait";
    case Turn::PortraitCounter:
        return "portrait flipped";
    }
    return "?";
}

Point frame_point(Turn turn, int x, int y)
{
    switch (turn) {
    case Turn::Landscape:
        break;
    case Turn::LandscapeFlipped:
        return {kScreenWidth - 1 - x, kScreenHeight - 1 - y};
    case Turn::PortraitClockwise:
        return {kScreenHeight - 1 - y, x};  // as Canvas::draw_quarter_turned()
    case Turn::PortraitCounter:
        return {y, kScreenWidth - 1 - x};
    }
    return {x, y};
}

// The panel's pixel (px, py) is the landscape screen's (799 - px, 479 - py),
// the panel being mounted upside down. For a portrait frame (480 wide, 120
// bytes a row) that is, turned clockwise, the frame's (py, 799 - px); turned
// counter-clockwise, its (479 - py, px). Each frame byte holds four pixels of
// one frame row, which land in four panel rows: the loops read each frame
// byte once, eight (mono) or four (gray) frame rows at a time.
namespace {

constexpr int kPortraitStride = kScreenHeight / 4;  // bytes in a portrait frame's row

void pack_portrait_mono(const uint8_t *src, bool clockwise, uint8_t *dst)
{
    constexpr int kOutStride = kScreenWidth / 8;
    for (int bx = 0; bx < kOutStride; ++bx) {  // panel pixels px = 8 bx .. 8 bx + 7
        for (int c = 0; c < kPortraitStride; ++c) {  // frame pixels x = 4 c .. 4 c + 3
            uint8_t out[4] = {0, 0, 0, 0};
            for (int i = 0; i < 8; ++i) {
                const int px = 8 * bx + i;
                const int sy = clockwise ? kScreenWidth - 1 - px : px;
                const uint8_t white = kTables.mono_nibble[src[sy * kPortraitStride + c]];  // bit p: pixel 4 c + p
                const auto bit = static_cast<uint8_t>(0x80 >> i);
                for (int p = 0; p < 4; ++p) {
                    if ((white >> p) & 1) {
                        out[p] = static_cast<uint8_t>(out[p] | bit);
                    }
                }
            }
            for (int p = 0; p < 4; ++p) {
                const int sx = 4 * c + p;
                const int py = clockwise ? sx : kScreenHeight - 1 - sx;
                dst[py * kOutStride + bx] = out[p];
            }
        }
    }
}

void pack_portrait_gray(const uint8_t *src, bool clockwise, uint8_t *dst)
{
    constexpr int kOutStride = kScreenWidth / 4;
    for (int bx = 0; bx < kOutStride; ++bx) {  // panel pixels px = 4 bx .. 4 bx + 3
        for (int c = 0; c < kPortraitStride; ++c) {
            uint8_t out[4] = {0, 0, 0, 0};
            for (int k = 0; k < 4; ++k) {
                const int px = 4 * bx + k;
                const int sy = clockwise ? kScreenWidth - 1 - px : px;
                const uint8_t byte = src[sy * kPortraitStride + c];
                for (int p = 0; p < 4; ++p) {
                    const int value = (byte >> (6 - 2 * p)) & 0x3;
                    out[p] = static_cast<uint8_t>(out[p] | (value << (6 - 2 * k)));
                }
            }
            for (int p = 0; p < 4; ++p) {
                const int sx = 4 * c + p;
                const int py = clockwise ? sx : kScreenHeight - 1 - sx;
                dst[py * kOutStride + bx] = out[p];
            }
        }
    }
}

}  // namespace

void pack_mono(const uint8_t *src, Turn turn, uint8_t *dst)
{
    constexpr size_t kPixels = static_cast<size_t>(kScreenWidth) * kScreenHeight;
    switch (turn) {
    case Turn::Landscape:
        rotate180_to_mono(src, dst, kPixels);
        break;
    case Turn::LandscapeFlipped:
        // Upside down on an upside-down panel: in order.
        for (size_t k = 0; k < kPixels / 8; ++k) {
            dst[k] = static_cast<uint8_t>((kTables.mono_ahead[src[2 * k]] << 4) | kTables.mono_ahead[src[2 * k + 1]]);
        }
        break;
    case Turn::PortraitClockwise:
    case Turn::PortraitCounter:
        pack_portrait_mono(src, turn == Turn::PortraitClockwise, dst);
        break;
    }
}

void pack_gray(const uint8_t *src, Turn turn, uint8_t *dst)
{
    switch (turn) {
    case Turn::Landscape:
        rotate180_2bpp(src, dst, kGrayFrameBytes);
        break;
    case Turn::LandscapeFlipped:
        std::memcpy(dst, src, kGrayFrameBytes);
        break;
    case Turn::PortraitClockwise:
    case Turn::PortraitCounter:
        pack_portrait_gray(src, turn == Turn::PortraitClockwise, dst);
        break;
    }
}

}  // namespace pip::gfx
