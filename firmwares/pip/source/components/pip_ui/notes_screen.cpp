#include "pip/ui/notes_screen.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "pip/gfx/fonts.h"
#include "pip/ui/chrome.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;

constexpr int kLeft = 24;
constexpr int kHeaderButtonY = 58;
constexpr int kHeaderButtonH = 52;
constexpr int kRowsTop = 118;
constexpr int kBannerBottom = 178;     // rows start here below the phone-page banner
constexpr int kLineHeight = 38;        // a note's text
constexpr int kNoteFirstBaseline = 150;

size_t next_char(const std::string &text, size_t at)
{
    ++at;
    while (at < text.size() && (static_cast<unsigned char>(text[at]) & 0xC0) == 0x80) {
        ++at;
    }
    return at;
}

// Lines of at most max_width: paragraphs at newlines, words at spaces, and
// words wider than a line broken between characters.
std::vector<std::string> wrap(const std::string &text, const gfx::Font &font, int max_width)
{
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        const std::string paragraph = text.substr(start, end - start);
        std::string line;
        size_t at = 0;
        while (at < paragraph.size()) {
            size_t word_end = paragraph.find(' ', at);
            if (word_end == std::string::npos) {
                word_end = paragraph.size();
            }
            const std::string word = paragraph.substr(at, word_end - at);
            const std::string joined = line.empty() ? word : line + " " + word;
            if (gfx::text_width(font, joined.c_str()) <= max_width) {
                line = joined;
            } else {
                if (!line.empty()) {
                    lines.push_back(line);
                    line.clear();
                }
                // A word too wide for a line on its own: break it.
                std::string piece;
                for (size_t c = 0; c < word.size();) {
                    const size_t next = next_char(word, c);
                    std::string longer = piece + word.substr(c, next - c);
                    if (!piece.empty() && gfx::text_width(font, longer.c_str()) > max_width) {
                        lines.push_back(piece);
                        longer = word.substr(c, next - c);
                    }
                    piece = std::move(longer);
                    c = next;
                }
                line = piece;
            }
            at = word_end + 1;
        }
        lines.push_back(line);
        start = end + 1;
    }
    return lines;
}

std::vector<std::string> note_lines(const notes::Entry &note, int width)
{
    if (note.body.empty()) {
        return {"This note is empty."};
    }
    return wrap(note.body, fonts::ui_sans_26, width);
}

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, {box.x - 4, box.y - 6, box.w + 8, box.h + 12});
}

void draw_title(Canvas &canvas, const std::string &title, int right)
{
    const std::string shown = fit_text(title, fonts::ui_sans_bold_40, right - kLeft);
    canvas.draw_text(kLeft, 100, shown.c_str(), fonts::ui_sans_bold_40, Gray::Black);
}

void draw_tick_box(Canvas &canvas, int x, int y, bool ticked)
{
    const Rect box = {x, y, 30, 30};
    if (!ticked) {
        canvas.stroke_rect(box, 3, Gray::Black);
        return;
    }
    canvas.fill_rect(box, Gray::Black);
    canvas.line({x + 7, y + 15}, {x + 13, y + 22}, 4, Gray::White);
    canvas.line({x + 13, y + 22}, {x + 24, y + 8}, 4, Gray::White);
}

int page_count(int items, int per_page)
{
    return std::max(1, (items + per_page - 1) / per_page);
}

}  // namespace

void NotesScreen::reset()
{
    view_ = View::Index;
    entry_id_ = 0;
    page_ = 0;
    index_page_ = 0;
    confirm_clear_ = false;
}

const notes::Entry *NotesScreen::open_entry() const
{
    return view_ == View::Index ? nullptr : notes::find(book_, entry_id_);
}

int NotesScreen::item_count() const
{
    const notes::Entry *entry = open_entry();
    switch (view_) {
    case View::Index:
        return static_cast<int>(book_.entries.size());
    case View::List:
        return entry != nullptr ? static_cast<int>(entry->items.size()) : 0;
    case View::Note:
        return entry != nullptr ? static_cast<int>(note_lines(*entry, right_ - kLeft).size()) : 0;
    }
    return 0;
}

bool NotesScreen::back()
{
    if (confirm_clear_) {
        confirm_clear_ = false;
        return true;
    }
    if (view_ == View::Index) {
        return false;
    }
    view_ = View::Index;
    page_ = index_page_;
    book_changed();  // clamps the page
    return true;
}

RefreshHint NotesScreen::activate(int target, int64_t now)
{
    const int pages = page_count(item_count(), rows_);
    switch (target) {
    case kTargetNotesUp:
        page_ = std::max(0, page_ - 1);
        return RefreshHint::Page;
    case kTargetNotesDown:
        page_ = std::min(pages - 1, page_ + 1);
        return RefreshHint::Page;
    case kTargetNotesPhone:
        request_ = Request::OpenPortal;
        return RefreshHint::Small;
    case kTargetNotesPhoneStop:
        request_ = Request::ClosePortal;
        return RefreshHint::Small;
    case kTargetNotesVoice:
        request_ = Request::OpenVoice;
        return RefreshHint::None;
    case kTargetNotesClear:
    case kTargetNotesClearNo:
        confirm_clear_ = target == kTargetNotesClear;
        return RefreshHint::Small;
    case kTargetNotesClearYes: {
        confirm_clear_ = false;
        notes::Edit edit;
        edit.op = notes::Op::ClearDone;
        edit.entry = entry_id_;
        if (notes::apply(book_, edit, now)) {
            changed_ = true;
        }
        book_changed();
        return RefreshHint::Page;
    }
    default:
        break;
    }
    if (target < kTargetNotesRowBase || target >= kTargetNotesRowBase + rows_) {
        return RefreshHint::None;
    }
    const int index = page_ * rows_ + (target - kTargetNotesRowBase);
    if (view_ == View::Index) {
        if (index >= static_cast<int>(book_.entries.size())) {
            return RefreshHint::None;
        }
        const notes::Entry &entry = book_.entries[book_.entries.size() - 1 - index];  // newest first
        view_ = entry.kind == notes::Kind::List ? View::List : View::Note;
        entry_id_ = entry.id;
        index_page_ = page_;
        page_ = 0;
        confirm_clear_ = false;
        return RefreshHint::Page;
    }
    const notes::Entry *list = open_entry();
    if (view_ != View::List || list == nullptr || index >= static_cast<int>(list->items.size())) {
        return RefreshHint::None;
    }
    const notes::Item &item = list->items[index];
    notes::Edit edit;
    edit.op = notes::Op::SetItem;
    edit.entry = list->id;
    edit.item = item.id;
    edit.done = item.done ? 0 : 1;
    if (notes::apply(book_, edit, now)) {
        changed_ = true;
    }
    return RefreshHint::Small;
}

RefreshHint NotesScreen::book_changed()
{
    RefreshHint hint = RefreshHint::Small;
    if (view_ != View::Index && open_entry() == nullptr) {
        view_ = View::Index;  // removed from the phone page
        page_ = index_page_;
        confirm_clear_ = false;
        hint = RefreshHint::Page;
    }
    const notes::Entry *entry = open_entry();
    if (confirm_clear_ && (entry == nullptr || entry->items.size() == notes::open_items(*entry))) {
        confirm_clear_ = false;  // nothing ticked any more
    }
    const int per_page = view_ == View::Note ? note_lines_ : rows_;
    page_ = std::clamp(page_, 0, page_count(item_count(), per_page) - 1);
    return hint;
}

const char *NotesScreen::back_label() const
{
    return view_ == View::Index ? "← Tools" : "← Notes";
}

bool NotesScreen::take_changed()
{
    const bool changed = changed_;
    changed_ = false;
    return changed;
}

NotesScreen::Request NotesScreen::take_request()
{
    const Request request = request_;
    request_ = Request::None;
    return request;
}

int NotesScreen::footer_y() const
{
    return bottom_ - 16 - kHeaderButtonH;
}

// Rows of kRowHeight from first_row: down to the bottom in landscape, to the
// footer row in portrait.
int NotesScreen::rows_between(int first_row) const
{
    const int end = portrait_ ? footer_y() - 10 : bottom_;
    return std::max(1, (end - first_row) / kRowHeight);
}

void NotesScreen::add_pager(Canvas &canvas, HitList &targets, int pages, int right, int y)
{
    if (pages <= 1) {
        return;
    }
    const Rect down = {right - 64, y, 64, kHeaderButtonH};
    const Rect up = {right - 136, y, 64, kHeaderButtonH};
    // At either end that button's place stays empty, so the other doesn't move.
    if (page_ > 0) {
        add_button(canvas, targets, kTargetNotesUp, up, "↑", false);
    }
    if (page_ < pages - 1) {
        add_button(canvas, targets, kTargetNotesDown, down, "↓", false);
    }
    char label[24];
    std::snprintf(label, sizeof(label), "%d/%d", page_ + 1, pages);
    canvas.draw_text(up.x - 12 - gfx::text_width(fonts::ui_sans_20, label), y + 34, label, fonts::ui_sans_20,
                     Gray::Black);
}

void NotesScreen::render(Canvas &canvas, const PortalView &portal, HitList &targets)
{
    if (view_ != View::Index && open_entry() == nullptr) {
        book_changed();
    }
    portrait_ = is_portrait(canvas);
    right_ = canvas.width() - kLeft;
    bottom_ = tab_top(canvas);
    note_lines_ = portrait_ ? (footer_y() - 12 - kNoteFirstBaseline) / kLineHeight + 1 : 7;
    const notes::Entry *entry = open_entry();
    if (view_ == View::Index || entry == nullptr) {
        const bool banner = portal.open || portal.joining || portal.line[0] != '\0';
        // Portrait's banner wraps the address onto a second line.
        const int first_row = banner ? (portrait_ ? kBannerBottom + 58 : kBannerBottom + 2) : kRowsTop;
        rows_ = rows_between(first_row);
        render_index(canvas, portal, targets, first_row);
    } else if (view_ == View::List) {
        rows_ = rows_between(kRowsTop);
        render_list(canvas, *entry, targets);
    } else {
        rows_ = note_lines_;
        render_note(canvas, *entry, targets);
    }
}

void NotesScreen::render_index(Canvas &canvas, const PortalView &portal, HitList &targets, int first_row)
{
    const int count = static_cast<int>(book_.entries.size());
    const int pages = page_count(count, rows_);
    page_ = std::min(page_, pages - 1);
    // Landscape: everything in the header. Portrait: Edit on phone and the
    // pages in the footer row, so the title and Voice keep the header.
    int right = right_;
    const int phone_y = portrait_ ? footer_y() : kHeaderButtonY;
    if (!portal.open && !portal.joining) {
        const Rect phone = portrait_ ? Rect{kLeft, phone_y, 210, kHeaderButtonH}
                                     : Rect{right_ - 210, phone_y, 210, kHeaderButtonH};
        add_button(canvas, targets, kTargetNotesPhone, phone, "Edit on phone", true);
        if (!portrait_) {
            right = right_ - 226;
        }
    }
    add_pager(canvas, targets, pages, right, phone_y);
    const int title_w = canvas.draw_text(kLeft, 100, "Notes", fonts::ui_sans_bold_40, Gray::Black);
    if (voice_count_ > 0) {
        char label[24];
        std::snprintf(label, sizeof(label), "Voice (%d)", voice_count_);
        add_button(canvas, targets, kTargetNotesVoice, {kLeft + title_w + 20, kHeaderButtonY, 150, kHeaderButtonH},
                   label, false);
    }

    if (first_row != kRowsTop) {
        // The phone page's banner.
        const int banner_bottom = first_row - 2;
        // Portrait: Stop beside the PIN, under the address's two lines.
        const Rect stop = portrait_ ? Rect{right_ - 120, banner_bottom - 56, 120, 48}
                                    : Rect{right_ - 120, 122, 120, 50};
        if (portal.open) {
            char line[96];
            std::snprintf(line, sizeof(line), "On your phone, open http://pip.local or http://%s", portal.address);
            const int lines = canvas.draw_wrapped(kLeft, 142, (portrait_ ? right_ : stop.x - 16) - kLeft, 2, line,
                                                  fonts::ui_sans_20, Gray::Black);
            std::snprintf(line, sizeof(line), "PIN %s", portal.pin);
            canvas.draw_text(kLeft, 142 + lines * fonts::ui_sans_20.line_height + 4, line, fonts::ui_sans_bold_22,
                             Gray::Black);
        } else if (portal.joining) {
            canvas.draw_wrapped(kLeft, 156, stop.x - 16 - kLeft, 2, "Joining your Wi-Fi for the phone page...",
                                fonts::ui_sans_20, Gray::Black);
        } else {
            canvas.draw_wrapped(kLeft, 156, right_ - kLeft, portrait_ ? 2 : 1, portal.line, fonts::ui_sans_20,
                                Gray::Black);
        }
        if (portal.open || portal.joining) {
            add_button(canvas, targets, kTargetNotesPhoneStop, stop, "Stop", false);
        }
        canvas.fill_rect({0, banner_bottom, canvas.width(), 2}, Gray::Black);
    }

    if (count == 0) {
        canvas.draw_text(kLeft, first_row + 44, "Nothing here yet.", fonts::ui_sans_bold_22, Gray::Black);
        canvas.draw_wrapped(kLeft, first_row + 86, right_ - kLeft, portrait_ ? 5 : 3,
                            "Tap Edit on phone to write lists and notes from your phone or computer. "
                            "Here you can tick items off as you go.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }
    for (int row = 0; row < rows_; ++row) {
        const int index = page_ * rows_ + row;
        if (index >= count) {
            break;
        }
        const notes::Entry &entry = book_.entries[count - 1 - index];  // newest first
        const int y = first_row + row * kRowHeight;
        char detail[32];
        if (entry.kind == notes::Kind::Note) {
            std::snprintf(detail, sizeof(detail), "note");
        } else if (entry.items.empty()) {
            std::snprintf(detail, sizeof(detail), "empty list");
        } else if (notes::open_items(entry) == 0) {
            std::snprintf(detail, sizeof(detail), "all done");
        } else {
            std::snprintf(detail, sizeof(detail), "%u of %u left", static_cast<unsigned>(notes::open_items(entry)),
                          static_cast<unsigned>(entry.items.size()));
        }
        const int detail_w = gfx::text_width(fonts::ui_sans_20, detail);
        canvas.draw_text(right_ - detail_w, y + 33, detail, fonts::ui_sans_20, Gray::Black);
        const std::string title = fit_text(entry.title, fonts::ui_sans_bold_22, right_ - kLeft - detail_w - 24);
        canvas.draw_text(kLeft, y + 33, title.c_str(), fonts::ui_sans_bold_22, Gray::Black);
        canvas.fill_rect({kLeft, y + kRowHeight - 1, right_ - kLeft, 1}, Gray::Black);
        targets.add(kTargetNotesRowBase + row, {0, y, canvas.width(), kRowHeight});
    }
}

void NotesScreen::render_list(Canvas &canvas, const notes::Entry &list, HitList &targets)
{
    const int count = static_cast<int>(list.items.size());
    const int pages = page_count(count, rows_);
    page_ = std::min(page_, pages - 1);
    const size_t ticked = list.items.size() - notes::open_items(list);
    if (confirm_clear_) {
        // Portrait asks in the header and answers in the footer row.
        char question[48];
        std::snprintf(question, sizeof(question), "Clear %u ticked item%s?", static_cast<unsigned>(ticked),
                      ticked == 1 ? "" : "s");
        canvas.draw_text(kLeft, 92, question, fonts::ui_sans_bold_22, Gray::Black);
        const int y = portrait_ ? footer_y() : kHeaderButtonY;
        add_button(canvas, targets, kTargetNotesClearYes, {right_ - 140, y, 140, kHeaderButtonH}, "Clear", true);
        add_button(canvas, targets, kTargetNotesClearNo, {right_ - 296, y, 140, kHeaderButtonH}, "Cancel", false);
    } else {
        int right = right_;
        if (portrait_) {
            // Portrait: the title has the header; Clear ticked and the pages the footer row.
            if (ticked > 0) {
                add_button(canvas, targets, kTargetNotesClear, {kLeft, footer_y(), 190, kHeaderButtonH},
                           "Clear ticked", false);
            }
            add_pager(canvas, targets, pages, right_, footer_y());
            draw_title(canvas, list.title, right_);
        } else {
            if (ticked > 0) {
                add_button(canvas, targets, kTargetNotesClear, {right_ - 190, kHeaderButtonY, 190, kHeaderButtonH},
                           "Clear ticked", false);
                right = right_ - 206;
            }
            add_pager(canvas, targets, pages, right, kHeaderButtonY);
            draw_title(canvas, list.title, right - (pages > 1 ? 200 : 16));
        }
    }

    if (count == 0) {
        canvas.draw_wrapped(kLeft, kRowsTop + 50, right_ - kLeft, portrait_ ? 3 : 2,
                            "Nothing on this list yet. Add items from your phone: Notes, Edit on phone.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }
    for (int row = 0; row < rows_; ++row) {
        const int index = page_ * rows_ + row;
        if (index >= count) {
            break;
        }
        const notes::Item &item = list.items[index];
        const int y = kRowsTop + row * kRowHeight;
        draw_tick_box(canvas, kLeft + 4, y + 11, item.done);
        const std::string text = fit_text(item.text, fonts::ui_sans_26, right_ - 72);
        const int text_w = canvas.draw_text(72, y + 36, text.c_str(), fonts::ui_sans_26, Gray::Black);
        if (item.done) {
            canvas.fill_rect({72, y + 26, text_w, 2}, Gray::Black);
        }
        targets.add(kTargetNotesRowBase + row, {0, y, canvas.width(), kRowHeight});
    }
}

void NotesScreen::render_note(Canvas &canvas, const notes::Entry &note, HitList &targets)
{
    const std::vector<std::string> lines = note_lines(note, right_ - kLeft);
    line_count_ = static_cast<int>(lines.size());
    const int pages = page_count(line_count_, note_lines_);
    page_ = std::min(page_, pages - 1);
    if (portrait_) {
        add_pager(canvas, targets, pages, right_, footer_y());
        draw_title(canvas, note.title, right_);
    } else {
        add_pager(canvas, targets, pages, right_, kHeaderButtonY);
        draw_title(canvas, note.title, pages > 1 ? right_ - 200 : right_);
    }
    for (int i = 0; i < note_lines_; ++i) {
        const int index = page_ * note_lines_ + i;
        if (index >= line_count_) {
            break;
        }
        canvas.draw_text(kLeft, kNoteFirstBaseline + i * kLineHeight, lines[index].c_str(), fonts::ui_sans_26,
                         Gray::Black);
    }
}

}  // namespace pip::ui
