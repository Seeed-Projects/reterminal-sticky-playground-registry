#include "pip/gfx/font.h"

namespace pip::gfx {

const Glyph *find_glyph(const Font &font, uint32_t codepoint)
{
    int low = 0;
    int high = static_cast<int>(font.glyph_count) - 1;
    while (low <= high) {
        const int mid = (low + high) / 2;
        const uint32_t found = font.glyphs[mid].codepoint;
        if (found == codepoint) {
            return &font.glyphs[mid];
        }
        if (found < codepoint) {
            low = mid + 1;
        } else {
            high = mid - 1;
        }
    }
    return codepoint == '?' ? nullptr : find_glyph(font, '?');
}

uint32_t next_codepoint(const char *&text)
{
    constexpr uint32_t kReplacement = 0xFFFD;
    const auto *s = reinterpret_cast<const unsigned char *>(text);
    const unsigned char lead = s[0];
    int length = 0;
    uint32_t codepoint = 0;
    if (lead < 0x80) {
        text += 1;
        return lead;
    }
    if ((lead & 0xE0) == 0xC0) {
        length = 2;
        codepoint = lead & 0x1F;
    } else if ((lead & 0xF0) == 0xE0) {
        length = 3;
        codepoint = lead & 0x0F;
    } else if ((lead & 0xF8) == 0xF0) {
        length = 4;
        codepoint = lead & 0x07;
    } else {
        text += 1;
        return kReplacement;
    }
    for (int i = 1; i < length; ++i) {
        if ((s[i] & 0xC0) != 0x80) {
            text += i;  // resynchronize on the byte that broke the sequence
            return kReplacement;
        }
        codepoint = (codepoint << 6) | (s[i] & 0x3F);
    }
    text += length;
    return codepoint;
}

int text_width(const Font &font, const char *utf8)
{
    int width = 0;
    const char *cursor = utf8;
    while (*cursor != '\0') {
        const Glyph *glyph = find_glyph(font, next_codepoint(cursor));
        if (glyph != nullptr) {
            width += glyph->advance;
        }
    }
    return width;
}

}  // namespace pip::gfx
