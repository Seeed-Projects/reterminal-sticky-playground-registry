#pragma once

#include "pip/gfx/canvas.h"

namespace pip::ui {

// Draws `text` as a QR code (medium error correction, with its four-module
// quiet zone) in a square at (x, y) no bigger than `max_size` pixels, using
// whole pixels per module. Returns the side drawn, or 0 when the text doesn't
// fit a QR code that size.
int draw_qr(gfx::Canvas &canvas, int x, int y, int max_size, const char *text);

}  // namespace pip::ui
