#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "pip/books/io.h"
#include "pip/books/text.h"
#include "pip/gfx/canvas.h"
#include "pip/gfx/font.h"

namespace pip::books {

// The fonts for one text size.
struct FontSet {
    const gfx::Font *regular = nullptr;
    const gfx::Font *italic = nullptr;
    const gfx::Font *bold = nullptr;
    const gfx::Font *bold_italic = nullptr;  // may be the bold one
    const gfx::Font *heading = nullptr;      // h1 and h2: bold, a size up
};

struct PageSpec {
    int width = 480;
    int height = 800;
    int margin_x = 24;
    int margin_top = 22;
    int margin_bottom = 44;  // the footer goes here
    int line_percent = 132;  // line spacing, in percent of the text size
    FontSet fonts;
};

// Where a page starts: an offset into the book text, and what the text before
// it left in force (the paragraph's kind and styles, if one is under way).
struct Cursor {
    uint32_t offset = 0;
    uint8_t state = 0;
    bool operator==(const Cursor &) const = default;
};

// One laid-out page.
struct Page {
    enum Slot : uint8_t { Regular, Italic, Bold, BoldItalic, Heading, kSlots };
    struct Run {
        int16_t x;
        int16_t baseline;
        uint8_t font;   // a Slot
        uint32_t text;  // into chars, NUL-terminated
    };
    struct Rule {
        int16_t x;
        int16_t y;
        int16_t w;
    };
    Cursor start;
    Cursor next;
    bool last = false;  // the book ends on this page
    std::vector<Run> runs;
    std::vector<Rule> rules;
    std::string chars;
};

// Reads the book text through a window, so laying out page after page reads
// each part of the card about once.
class TextWindow {
public:
    TextWindow(Source &source, size_t capacity) : source_(source), buffer_(capacity) {}
    uint32_t size() const { return source_.size(); }
    // Up to `want` bytes at `offset` (fewer at the end).
    std::string_view at(uint32_t offset, size_t want);

private:
    Source &source_;
    std::vector<char> buffer_;
    uint32_t base_ = 0;
    size_t length_ = 0;
    bool loaded_ = false;
};

// Lays out the book text (text.h) into pages: greedy line filling, justified
// body text, breaks at spaces, after hyphens and dashes, and at soft hyphens
// (drawn as "-"); a word wider than a line is cut where it must be.
class Layout {
public:
    static constexpr size_t kWindow = 16 * 1024;  // a page never needs more text than this

    explicit Layout(const PageSpec &spec);
    const PageSpec &spec() const { return spec_; }
    // Changes whenever anything that moves page breaks does: the cached page
    // index is keyed by it.
    uint32_t key() const { return key_; }

    // Lays out the page at `start` into `out`, or only measures it when `out`
    // is null. Returns where the next page starts; at the end of the text its
    // offset is the text's size.
    Cursor page(TextWindow &text, Cursor start, Page *out) const;

    const gfx::Font &font(int slot) const { return *fonts_[slot]; }

private:
    int advance(int slot, uint32_t codepoint) const;
    int line_height_for(const gfx::Font &font) const;

    PageSpec spec_;
    const gfx::Font *fonts_[Page::kSlots] = {};
    uint8_t ascii_[Page::kSlots][128] = {};
    uint32_t key_ = 0;
};

// Every page's start, from the first. `progress` (with the offset reached)
// may stop it by returning false; the result is then empty.
std::vector<Cursor> paginate(TextWindow &text, const Layout &layout,
                             const std::function<bool(uint32_t)> &progress = {});

// The page holding `offset`.
size_t page_of(const std::vector<Cursor> &pages, uint32_t offset);

void draw_page(gfx::Canvas &canvas, const Page &page, const Layout &layout);

}  // namespace pip::books
