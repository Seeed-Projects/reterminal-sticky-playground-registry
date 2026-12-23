#include "pip/books/layout.h"

#include <algorithm>
#include <cstring>

namespace pip::books {
namespace {

using text::Kind;

constexpr uint32_t kLayoutVersion = 1;  // bump when the same text and fonts would break pages differently

constexpr uint8_t kStateKind = 0x0F;
constexpr uint8_t kStateItalic = 0x10;
constexpr uint8_t kStateBold = 0x20;
constexpr uint8_t kStateMid = 0x40;

constexpr uint32_t kSoftHyphen = 0x00AD;
constexpr uint32_t kZeroWidthSpace = 0x200B;

uint8_t pack(Kind kind, bool italic, bool bold, bool mid)
{
    return static_cast<uint8_t>(static_cast<uint8_t>(kind) | (italic ? kStateItalic : 0) | (bold ? kStateBold : 0) |
                                (mid ? kStateMid : 0));
}

bool is_style_code(char c)
{
    return c >= text::kItalicOn && c <= text::kBoldOff;
}

void apply_style(char c, bool &italic, bool &bold)
{
    switch (c) {
    case text::kItalicOn:
        italic = true;
        break;
    case text::kItalicOff:
        italic = false;
        break;
    case text::kBoldOn:
        bold = true;
        break;
    case text::kBoldOff:
        bold = false;
        break;
    default:
        break;
    }
}

// One UTF-8 character at s[i], never reading past the end of s.
uint32_t decode(std::string_view s, size_t &i)
{
    const auto lead = static_cast<unsigned char>(s[i]);
    if (lead < 0x80) {
        ++i;
        return lead;
    }
    const int length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    if (length == 1 || i + length > s.size()) {
        ++i;
        return 0xFFFD;
    }
    uint32_t cp = lead & (length == 2 ? 0x1F : length == 3 ? 0x0F : 0x07);
    for (int k = 1; k < length; ++k) {
        const auto c = static_cast<unsigned char>(s[i + k]);
        if ((c & 0xC0) != 0x80) {
            i += k;
            return 0xFFFD;
        }
        cp = (cp << 6) | (c & 0x3F);
    }
    i += length;
    return cp;
}

int slot_for(Kind kind, bool italic, bool bold)
{
    if (kind == Kind::Heading) {
        return Page::Heading;
    }
    if (kind == Kind::Subheading) {
        bold = true;
    }
    if (bold) {
        return italic ? Page::BoldItalic : Page::Bold;
    }
    return italic ? Page::Italic : Page::Regular;
}

uint32_t fnv(uint32_t hash, const void *data, size_t len)
{
    const auto *bytes = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < len; ++i) {
        hash = (hash ^ bytes[i]) * 16777619u;
    }
    return hash;
}

struct Placed {
    size_t begin;
    size_t end;
    int width;
    int glue;
    bool soft;  // ends at a soft hyphen
    bool italic;
    bool bold;
};

}  // namespace

std::string_view TextWindow::at(uint32_t offset, size_t want)
{
    const uint32_t total = source_.size();
    if (offset >= total || buffer_.empty()) {
        return {};
    }
    want = std::min({want, buffer_.size(), static_cast<size_t>(total - offset)});
    if (!loaded_ || offset < base_ || offset + want > base_ + length_) {
        // Reading on through the book, the window's tail is still good: keep
        // it, and read only what follows.
        size_t kept = 0;
        if (loaded_ && offset >= base_ && offset < base_ + length_) {
            kept = base_ + length_ - offset;
            std::memmove(buffer_.data(), buffer_.data() + (offset - base_), kept);
        }
        base_ = offset;
        const size_t room = std::min<size_t>(buffer_.size(), total - offset);
        length_ = kept + source_.read(offset + static_cast<uint32_t>(kept), buffer_.data() + kept, room - kept);
        loaded_ = true;
        want = std::min(want, length_);
    }
    return {buffer_.data() + (offset - base_), want};
}

Layout::Layout(const PageSpec &spec) : spec_(spec)
{
    const FontSet &f = spec.fonts;
    fonts_[Page::Regular] = f.regular;
    fonts_[Page::Italic] = f.italic != nullptr ? f.italic : f.regular;
    fonts_[Page::Bold] = f.bold != nullptr ? f.bold : f.regular;
    fonts_[Page::BoldItalic] = f.bold_italic != nullptr ? f.bold_italic : fonts_[Page::Bold];
    fonts_[Page::Heading] = f.heading != nullptr ? f.heading : fonts_[Page::Bold];
    uint32_t key = 2166136261u;
    const int numbers[] = {static_cast<int>(kLayoutVersion), text::kVersion, spec.width,         spec.height,
                           spec.margin_x, spec.margin_top, spec.margin_bottom, spec.line_percent};
    key = fnv(key, numbers, sizeof(numbers));
    for (int slot = 0; slot < Page::kSlots; ++slot) {
        const gfx::Font &font = *fonts_[slot];
        key = fnv(key, font.name, std::strlen(font.name));
        key = fnv(key, &font.size_px, 1);
        for (uint32_t cp = 0; cp < 128; ++cp) {
            const gfx::Glyph *glyph = cp >= 0x20 ? gfx::find_glyph(font, cp) : nullptr;
            ascii_[slot][cp] = glyph != nullptr ? glyph->advance : 0;
        }
    }
    key_ = key;
}

int Layout::line_height_for(const gfx::Font &font) const
{
    return std::max<int>((font.size_px * spec_.line_percent + 50) / 100, font.size_px + 2);
}

int Layout::advance(int slot, uint32_t codepoint) const
{
    if (codepoint < 128) {
        return ascii_[slot][codepoint];
    }
    if (codepoint == kSoftHyphen || codepoint == kZeroWidthSpace) {
        return 0;
    }
    const gfx::Glyph *glyph = gfx::find_glyph(*fonts_[slot], codepoint);
    return glyph != nullptr ? glyph->advance : 0;
}

Cursor Layout::page(TextWindow &text, Cursor start, Page *out) const
{
    if (out != nullptr) {
        out->start = start;
        out->last = false;
        out->runs.clear();
        out->rules.clear();
        out->chars.clear();
    }
    const uint32_t total = text.size();
    const std::string_view w = text.at(start.offset, kWindow);
    const bool reaches_end = start.offset + w.size() >= total;
    const gfx::Font &body_font = *fonts_[Page::Regular];
    const int em = body_font.size_px;
    const int body_line = line_height_for(body_font);
    const int left = spec_.margin_x;
    const int right = spec_.width - spec_.margin_x;
    const int bottom = spec_.height - spec_.margin_bottom;

    const auto finish = [&](size_t at, uint8_t state) {
        Cursor next{start.offset + static_cast<uint32_t>(at), state};
        if (next.offset >= total) {
            next = {total, 0};
            if (out != nullptr) {
                out->last = true;
            }
        }
        if (out != nullptr) {
            out->next = next;
        }
        return next;
    };
    // Appends text for one run; returns its index into chars.
    const auto add_run = [&](int x, int baseline, int slot, std::string_view bytes) {
        out->runs.push_back({static_cast<int16_t>(x), static_cast<int16_t>(baseline), static_cast<uint8_t>(slot),
                             static_cast<uint32_t>(out->chars.size())});
        out->chars.append(bytes);
        out->chars.push_back('\0');
    };

    Kind kind = static_cast<Kind>(start.state & kStateKind);
    if (static_cast<int>(kind) >= text::kKinds) {
        kind = Kind::Body;
    }
    bool italic = (start.state & kStateItalic) != 0;
    bool bold = (start.state & kStateBold) != 0;
    bool mid = (start.state & kStateMid) != 0;
    size_t pos = 0;
    int y = spec_.margin_top;
    bool any = false;
    std::vector<Placed> placed;
    placed.reserve(64);

    while (true) {
        if (pos >= w.size()) {
            return finish(pos, 0);
        }
        const size_t para_start = pos;
        if (!mid) {
            kind = Kind::Body;
            italic = false;
            bold = false;
            if (text::is_kind_byte(w[pos])) {
                kind = static_cast<Kind>(w[pos] - text::kKindBase);
                ++pos;
            }
            if (kind == Kind::PageBreak || kind == Kind::Rule) {
                const size_t end = w.find(text::kParagraphEnd, pos);
                const size_t after = end == std::string_view::npos ? w.size() : end + 1;
                if (kind == Kind::PageBreak) {
                    if (any) {
                        return finish(after, 0);
                    }
                } else {
                    if (any && y + body_line > bottom) {
                        return finish(para_start, 0);
                    }
                    if (out != nullptr) {
                        const int width = (right - left) / 3;
                        out->rules.push_back({static_cast<int16_t>(left + (right - left - width) / 2),
                                              static_cast<int16_t>(y + body_line / 2 - 1),
                                              static_cast<int16_t>(width)});
                    }
                    y += body_line;
                    any = true;
                }
                pos = after;
                continue;
            }
            if (pos < w.size() && w[pos] == text::kParagraphEnd) {  // a blank line
                ++pos;
                if (any) {
                    y += body_line;
                    if (y >= bottom) {
                        return finish(pos, 0);
                    }
                }
                continue;
            }
            if (any) {
                y += kind == Kind::Heading ? body_line : kind == Kind::Subheading ? body_line / 2 : body_line / 5;
            }
        }

        const gfx::Font &line_font = *fonts_[kind == Kind::Heading ? Page::Heading : Page::Regular];
        const int line_height = line_height_for(line_font);
        // The ascent sits in the line's height the way the font's own spacing would place it.
        const int ascent = line_font.ascent - (line_font.line_height - line_height) / 2;
        int inset_left = 0;
        int inset_right = 0;
        int indent = 0;
        bool justify = true;
        bool center = false;
        switch (kind) {
        case Kind::Body:
            indent = em * 3 / 2;
            break;
        case Kind::Quote:
            inset_left = inset_right = em * 3 / 2;
            break;
        case Kind::Verse:
            inset_left = em;
            justify = false;
            break;
        case Kind::Item:
            inset_left = em * 3 / 2;
            break;
        case Kind::Heading:
        case Kind::Subheading:
        case Kind::Centered:
            center = true;
            justify = false;
            break;
        default:
            break;
        }
        bool first_line = !mid;
        bool after_break = !mid;  // verse: this line starts one of the poem's own lines

        while (true) {
            if (any && y + line_height > bottom) {
                if (first_line) {
                    return finish(para_start, 0);  // the whole paragraph goes to the next page
                }
                return finish(pos, pack(kind, italic, bold, true));
            }
            const int line_left = left + inset_left + (first_line ? indent : 0) +
                                  (kind == Kind::Verse && !after_break ? em * 3 / 2 : 0);
            const int avail = right - inset_right - line_left;

            placed.clear();
            int x = 0;
            bool paragraph_ends = false;
            bool forced = false;
            bool ran_out = false;
            size_t p = pos;
            bool it = italic;
            bool bd = bold;
            size_t resume = pos;
            bool resume_it = it;
            bool resume_bd = bd;
            while (true) {
                bool space = false;
                while (p < w.size() && (w[p] == ' ' || is_style_code(w[p]))) {
                    if (w[p] == ' ') {
                        space = true;
                    } else {
                        apply_style(w[p], it, bd);
                    }
                    ++p;
                }
                if (p >= w.size()) {
                    if (reaches_end) {
                        paragraph_ends = true;
                    } else {
                        ran_out = true;
                    }
                    break;
                }
                if (w[p] == text::kParagraphEnd) {
                    paragraph_ends = true;
                    ++p;
                    break;
                }
                if (w[p] == text::kLineBreak) {
                    forced = true;
                    ++p;
                    break;
                }
                // One piece: up to a space, or just after a hyphen, a dash or a soft hyphen.
                const size_t begin = p;
                const bool begin_it = it;
                const bool begin_bd = bd;
                int width = 0;
                bool soft = false;
                while (p < w.size()) {
                    const char c = w[p];
                    if (c == ' ' || c == text::kParagraphEnd || c == text::kLineBreak) {
                        break;
                    }
                    if (is_style_code(c)) {
                        apply_style(c, it, bd);
                        ++p;
                        continue;
                    }
                    size_t q = p;
                    const uint32_t cp = decode(w, q);
                    p = q;
                    if (cp == kSoftHyphen) {
                        soft = true;
                        break;
                    }
                    if (cp == kZeroWidthSpace) {
                        break;
                    }
                    width += advance(slot_for(kind, it, bd), cp);
                    if (cp == '-' || cp == 0x2013 || cp == 0x2014 || cp == '/') {
                        break;
                    }
                }
                const int glue = space && !placed.empty() ? advance(slot_for(kind, begin_it, begin_bd), ' ') : 0;
                if (x + glue + width <= avail) {
                    placed.push_back({begin, p, width, glue, soft, begin_it, begin_bd});
                    x += glue + width;
                    resume = p;
                    resume_it = it;
                    resume_bd = bd;
                    continue;
                }
                if (placed.empty()) {
                    // Wider than the line: cut it where it must be (at least one character).
                    size_t cut = begin;
                    int cut_width = 0;
                    bool cut_it = begin_it;
                    bool cut_bd = begin_bd;
                    while (cut < p) {
                        if (is_style_code(w[cut])) {
                            apply_style(w[cut], cut_it, cut_bd);
                            ++cut;
                            continue;
                        }
                        size_t q = cut;
                        const uint32_t cp = decode(w, q);
                        const int a = advance(slot_for(kind, cut_it, cut_bd), cp);
                        if (cut_width + a > avail && cut_width > 0) {
                            break;
                        }
                        cut_width += a;
                        cut = q;
                    }
                    placed.push_back({begin, cut, cut_width, 0, false, begin_it, begin_bd});
                    x = cut_width;
                    resume = cut;
                    resume_it = cut_it;
                    resume_bd = cut_bd;
                    break;
                }
                resume = begin;  // the next line starts with this piece
                resume_it = begin_it;
                resume_bd = begin_bd;
                break;
            }
            if (ran_out) {
                // A page longer than the window: end it before this line.
                return finish(pos, pack(kind, italic, bold, !first_line));
            }
            if (paragraph_ends || forced) {
                resume = p;
                resume_it = it;
                resume_bd = bd;
            }

            if (out != nullptr) {
                const int baseline = y + ascent;
                const bool last_line = paragraph_ends || forced;
                const int extra = avail - x;
                int gaps = 0;
                for (size_t i = 1; i < placed.size(); ++i) {
                    gaps += placed[i].glue > 0 ? 1 : 0;
                }
                const bool stretch = justify && !last_line && gaps > 0 && extra > 0 && extra * 10 < avail * 4;
                int pen = line_left + (center && extra > 0 ? extra / 2 : 0);
                if (first_line && kind == Kind::Item) {
                    add_run(left + inset_left - em, baseline, Page::Regular, "\xE2\x80\xA2");  // •
                }
                int gap = 0;
                for (size_t i = 0; i < placed.size(); ++i) {
                    const Placed &piece = placed[i];
                    if (i > 0 && piece.glue > 0) {
                        pen += piece.glue;
                        if (stretch) {
                            pen += extra / gaps + (gap < extra % gaps ? 1 : 0);
                            ++gap;
                        }
                    }
                    bool s_it = piece.italic;
                    bool s_bd = piece.bold;
                    int slot = slot_for(kind, s_it, s_bd);
                    int run_x = pen;
                    size_t run_start = out->chars.size();
                    bool run_open = false;
                    for (size_t q = piece.begin; q < piece.end;) {
                        if (is_style_code(w[q])) {
                            if (run_open) {
                                out->chars.push_back('\0');
                                run_open = false;
                            }
                            apply_style(w[q], s_it, s_bd);
                            slot = slot_for(kind, s_it, s_bd);
                            ++q;
                            continue;
                        }
                        size_t r = q;
                        const uint32_t cp = decode(w, r);
                        if (cp != kSoftHyphen && cp != kZeroWidthSpace) {
                            if (!run_open) {
                                run_start = out->chars.size();
                                out->runs.push_back({static_cast<int16_t>(run_x), static_cast<int16_t>(baseline),
                                                     static_cast<uint8_t>(slot), static_cast<uint32_t>(run_start)});
                                run_open = true;
                            }
                            out->chars.append(w.substr(q, r - q));
                            run_x += advance(slot, cp);
                        }
                        q = r;
                    }
                    if (run_open) {
                        out->chars.push_back('\0');
                    }
                    pen = run_x;
                }
                if (!last_line && !placed.empty() && placed.back().soft && resume == placed.back().end) {
                    add_run(pen, baseline, slot_for(kind, resume_it, resume_bd), "-");
                }
            }

            any = true;
            y += line_height;
            pos = resume;
            italic = resume_it;
            bold = resume_bd;
            first_line = false;
            after_break = forced;
            mid = true;
            if (paragraph_ends) {
                mid = false;
                y += kind == Kind::Heading ? body_line / 2 : kind == Kind::Subheading ? body_line / 4 : 0;
                break;
            }
        }
    }
}

std::vector<Cursor> paginate(TextWindow &text, const Layout &layout, const std::function<bool(uint32_t)> &progress)
{
    std::vector<Cursor> pages;
    Cursor at{0, 0};
    const uint32_t total = text.size();
    do {
        pages.push_back(at);
        const Cursor next = layout.page(text, at, nullptr);
        if (next.offset <= at.offset) {
            break;  // no progress: never expected, but never loop
        }
        at = next;
        if (progress && pages.size() % 16 == 0 && !progress(at.offset)) {
            return {};
        }
    } while (at.offset < total);
    return pages;
}

size_t page_of(const std::vector<Cursor> &pages, uint32_t offset)
{
    const auto it = std::upper_bound(pages.begin(), pages.end(), offset,
                                     [](uint32_t value, const Cursor &c) { return value < c.offset; });
    return it == pages.begin() ? 0 : static_cast<size_t>(it - pages.begin() - 1);
}

void draw_page(gfx::Canvas &canvas, const Page &page, const Layout &layout)
{
    for (const Page::Run &run : page.runs) {
        canvas.draw_text(run.x, run.baseline, page.chars.c_str() + run.text, layout.font(run.font), gfx::Gray::Black);
    }
    for (const Page::Rule &rule : page.rules) {
        canvas.fill_rect({rule.x, rule.y, rule.w, 2}, gfx::Gray::Black);
    }
}

}  // namespace pip::books
