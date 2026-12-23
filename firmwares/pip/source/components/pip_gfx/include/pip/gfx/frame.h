#pragma once

#include <cstddef>
#include <cstdint>

#include "pip/gfx/canvas.h"

// Conversions from a canvas frame to the layouts the panel expects. The Sticky
// panel is mounted rotated 180 degrees, so every conversion also rotates.
namespace pip::gfx {

// How a frame lies on the panel, for the way Pip is held (plan §3.16).
// Landscape frames are 800×480 and portrait ones 480×800: the same bytes.
enum class Turn : uint8_t {
    Landscape,          // as Pip has always drawn
    LandscapeFlipped,   // upside down: the buttons on the other side
    PortraitClockwise,  // Pip turned a quarter clockwise: the frame's top along the landscape screen's left edge
    PortraitCounter,    // turned a quarter the other way: its top along the right edge
};

inline bool is_portrait(Turn turn)
{
    return turn == Turn::PortraitClockwise || turn == Turn::PortraitCounter;
}
const char *turn_name(Turn turn);

// Where a point on the landscape screen (as touch reports it) is in a frame
// shown with `turn`.
Point frame_point(Turn turn, int x, int y);

// 2-bit frame -> 2-bit frame rotated 180 degrees. src and dst must not overlap.
void rotate180_2bpp(const uint8_t *src, uint8_t *dst, size_t bytes);

// 2-bit frame -> 1-bit frame rotated 180 degrees, MSB first, 1 = white.
// Light and White become white; Dark and Black become black.
void rotate180_to_mono(const uint8_t *src, uint8_t *dst, size_t pixel_count);

// A whole frame, in its own shape, laid on the panel for `turn`: 1-bit
// (MSB first, 1 = white, as rotate180_to_mono) or 2-bit. One pass each, so a
// portrait frame costs no extra copy. src and dst must not overlap.
void pack_mono(const uint8_t *src, Turn turn, uint8_t *dst);
void pack_gray(const uint8_t *src, Turn turn, uint8_t *dst);

}  // namespace pip::gfx
