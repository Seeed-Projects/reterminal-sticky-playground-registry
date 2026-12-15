#pragma once

#include <cstdint>

namespace pip::gfx {

// One glyph of a 1-bit bitmap font. Bits are packed MSB first, row after row,
// with no padding between rows.
struct Glyph {
    uint32_t codepoint;
    uint32_t offset;  // first byte of this glyph's bits in Font::bitmap
    uint8_t width;
    uint8_t height;
    int8_t left;      // pen x to the glyph's left edge
    int8_t top;       // baseline to the glyph's top edge (negative is above)
    uint8_t advance;
};

struct Font {
    const char *name;
    uint8_t size_px;
    uint8_t line_height;
    uint8_t ascent;
    uint8_t descent;
    const Glyph *glyphs;  // sorted by codepoint
    uint16_t glyph_count;
    const uint8_t *bitmap;
};

// Returns the glyph for codepoint, falling back to '?', or nullptr.
const Glyph *find_glyph(const Font &font, uint32_t codepoint);

// Decodes one UTF-8 sequence and advances text. Malformed input yields U+FFFD.
uint32_t next_codepoint(const char *&text);

int text_width(const Font &font, const char *utf8);

}  // namespace pip::gfx
