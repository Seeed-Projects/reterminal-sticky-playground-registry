#include "pip/ui/reader_screen.h"

#include <algorithm>
#include <cstdio>

#include "pip/gfx/fonts.h"
#include "pip/ui/chrome.h"
#include "pip/ui/reader_fonts.h"
#include "pip/ui/screens.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;

constexpr int kPageWidth = gfx::kScreenHeight;  // the book views are portrait: 480 x 800
constexpr int kPageHeight = gfx::kScreenWidth;
constexpr int kMenuZone = 110;      // a tap this near the page's top opens the menu
constexpr int kPreviousZone = 160;  // one this near its left goes back a page
constexpr int kSide = 24;
constexpr int kLibraryTop = 58;
constexpr int kLibraryRowHeight = 76;
constexpr int kChapterTop = 92;
constexpr int kChapterRowHeight = 54;

// A rectangle on the turned page, on the landscape screen. Clockwise, the
// screen's (x, y) shows the page's (479 - y, x).
Rect to_screen(const Rect &r, bool clockwise)
{
    if (clockwise) {
        return {r.y, gfx::kScreenHeight - r.x - r.w, r.h, r.w};
    }
    return {gfx::kScreenWidth - r.y - r.h, r.x, r.h, r.w};
}

}  // namespace

void ReaderScreen::reset()
{
    view_ = View::Library;
    shelf_ = Shelf::Looking;
    request_ = Request::Library;
}

bool ReaderScreen::back()
{
    switch (view_) {
    case View::Chapters:
    case View::Marks:
        view_ = View::Menu;
        return true;
    case View::Menu:
        view_ = View::Page;
        return true;
    case View::Page:
        view_ = View::Library;
        request_ = Request::Close;
        return true;
    case View::Busy:
        return true;  // the work finishes first
    case View::Library:
        break;
    }
    return false;
}

RefreshHint ReaderScreen::turn(int step)
{
    if (view_ != View::Page || book_ == nullptr) {
        return RefreshHint::None;
    }
    const int before = book_->page();
    book_->go_to_page(before + step);
    if (book_->page() == before) {
        return RefreshHint::None;
    }
    moved_ = true;
    return RefreshHint::Turn;
}

int ReaderScreen::swipe_step(input::Kind kind) const
{
    if (view_ != View::Page) {
        return 0;
    }
    if (direct_) {
        // The page upright: a swipe right to left turns forward.
        return kind == input::Kind::SwipeLeft ? 1 : kind == input::Kind::SwipeRight ? -1 : 0;
    }
    if (kind != input::Kind::SwipeUp && kind != input::Kind::SwipeDown) {
        return 0;
    }
    // A swipe towards the page's left edge turns forward, like a paper page.
    const bool towards_left = clockwise_ ? kind == input::Kind::SwipeDown : kind == input::Kind::SwipeUp;
    return towards_left ? 1 : -1;
}

RefreshHint ReaderScreen::activate(int target)
{
    if (target >= kTargetLibraryRow && target < kTargetLibraryRow + kMaxLibraryRows) {
        const int index = library_page_ * library_rows_ + (target - kTargetLibraryRow);
        if (index >= static_cast<int>(books_.size())) {
            return RefreshHint::None;
        }
        chosen_ = index;
        if (books_[static_cast<size_t>(index)].open && book_ != nullptr) {
            view_ = View::Page;
        } else {
            request_ = Request::Open;
        }
        note_.clear();
        return RefreshHint::Page;
    }
    switch (target) {
    case kTargetLibraryUp:
    case kTargetLibraryDown: {
        const int pages = std::max(1, (static_cast<int>(books_.size()) + library_rows_ - 1) / library_rows_);
        library_page_ = std::clamp(library_page_ + (target == kTargetLibraryDown ? 1 : -1), 0, pages - 1);
        return RefreshHint::Page;
    }
    case kTargetLibraryLook:
        shelf_ = Shelf::Looking;
        request_ = Request::Scan;
        note_.clear();
        return RefreshHint::Page;
    case kTargetReaderMenu:
        view_ = View::Menu;
        return RefreshHint::Page;
    case kTargetReaderPrevious:
        return turn(-1);
    case kTargetReaderNext:
        return turn(1);
    case kTargetReaderResume:
        view_ = View::Page;
        return RefreshHint::Page;
    case kTargetReaderChapters:
        if (book_ != nullptr) {
            view_ = View::Chapters;
            chapter_page_ = std::max(0, book_->chapter()) / kChapterRows;
        }
        return RefreshHint::Page;
    case kTargetReaderSmaller:
    case kTargetReaderLarger: {
        const int size = std::clamp(size_ + (target == kTargetReaderLarger ? 1 : -1), 0, kReaderSizes - 1);
        if (size == size_) {
            return RefreshHint::None;
        }
        size_ = size;
        moved_ = true;
        request_ = Request::Relayout;
        return RefreshHint::Small;
    }
    case kTargetReaderTurn:
        clockwise_ = !clockwise_;
        moved_ = true;
        return RefreshHint::Page;
    case kTargetReaderLibrary:
        view_ = View::Library;
        request_ = Request::Close;
        return RefreshHint::Page;
    case kTargetChapterUp:
    case kTargetChapterDown:
        chapter_page_ = std::clamp(chapter_page_ + (target == kTargetChapterDown ? 1 : -1), 0, chapter_pages() - 1);
        return RefreshHint::Page;
    case kTargetChapterBack:
    case kTargetMarkBack:
        view_ = View::Menu;
        return RefreshHint::Page;
    case kTargetReaderMark: {
        // Adds a bookmark where the page starts, or removes the page's; then
        // back to the page, where the ribbon shows which.
        if (book_ == nullptr) {
            return RefreshHint::None;
        }
        const auto [first, last] = marks_on_page();
        if (first != last) {
            marks_.erase(marks_.begin() + static_cast<ptrdiff_t>(first), marks_.begin() + static_cast<ptrdiff_t>(last));
        } else if (marks_room_) {
            marks_.insert(marks_.begin() + static_cast<ptrdiff_t>(first), book_->offset());
        } else {
            return RefreshHint::None;
        }
        marks_changed_ = true;
        view_ = View::Page;
        return RefreshHint::Page;
    }
    case kTargetReaderMarks:
        if (book_ != nullptr) {
            // Opens on the list's page with the first bookmark from here on.
            view_ = View::Marks;
            const auto from = std::lower_bound(marks_.begin(), marks_.end(), book_->offset());
            const int index = std::min(static_cast<int>(from - marks_.begin()), std::max(0, static_cast<int>(marks_.size()) - 1));
            mark_page_ = index / kChapterRows;
        }
        return RefreshHint::Page;
    case kTargetMarkUp:
    case kTargetMarkDown:
        mark_page_ = std::clamp(mark_page_ + (target == kTargetMarkDown ? 1 : -1), 0, mark_pages() - 1);
        return RefreshHint::Page;
    default:
        break;
    }
    if (target >= kTargetMarkRow && target < kTargetMarkRow + kChapterRows && book_ != nullptr) {
        const size_t index = static_cast<size_t>(mark_page_ * kChapterRows + (target - kTargetMarkRow));
        if (index < marks_.size()) {
            book_->go_to_offset(marks_[index]);
            view_ = View::Page;
            moved_ = true;
            return RefreshHint::Page;
        }
    }
    if (target >= kTargetChapterRow && target < kTargetChapterRow + kChapterRows && book_ != nullptr) {
        const size_t index = static_cast<size_t>(chapter_page_ * kChapterRows + (target - kTargetChapterRow));
        if (index < book_->meta().chapters.size()) {
            book_->go_to_offset(book_->meta().chapters[index].offset);
            view_ = View::Page;
            moved_ = true;
            return RefreshHint::Page;
        }
    }
    return RefreshHint::None;
}

void ReaderScreen::set_shelf(Shelf shelf, std::vector<LibraryEntry> books)
{
    shelf_ = shelf;
    books_ = std::move(books);
    const int pages = std::max(1, (static_cast<int>(books_.size()) + library_rows_ - 1) / library_rows_);
    library_page_ = std::clamp(library_page_, 0, pages - 1);
    chosen_ = -1;
}

const LibraryEntry *ReaderScreen::chosen() const
{
    return chosen_ >= 0 && chosen_ < static_cast<int>(books_.size()) ? &books_[static_cast<size_t>(chosen_)]
                                                                       : nullptr;
}

void ReaderScreen::set_busy(std::string title, std::string line)
{
    view_ = View::Busy;
    busy_title_ = std::move(title);
    busy_line_ = std::move(line);
}

void ReaderScreen::opened(books::OpenBook *book)
{
    book_ = book;
    view_ = book != nullptr ? View::Page : View::Library;
    note_.clear();
    for (size_t i = 0; i < books_.size(); ++i) {
        books_[i].open = static_cast<int>(i) == chosen_;
    }
}

void ReaderScreen::failed(std::string line)
{
    view_ = book_ != nullptr ? View::Page : View::Library;
    note_ = std::move(line);
}

void ReaderScreen::closed()
{
    book_ = nullptr;
    marks_.clear();
    marks_room_ = true;
    marks_changed_ = false;
    mark_page_ = 0;
    for (LibraryEntry &entry : books_) {
        entry.open = false;
    }
    if (view_ != View::Busy) {
        view_ = View::Library;
    }
}

void ReaderScreen::set_prefs(int size, bool clockwise)
{
    size_ = std::clamp(size, 0, kReaderSizes - 1);
    clockwise_ = clockwise;
}

void ReaderScreen::set_clockwise(bool clockwise)
{
    if (clockwise != clockwise_) {
        clockwise_ = clockwise;
        moved_ = true;
    }
}

bool ReaderScreen::take_moved()
{
    const bool moved = moved_;
    moved_ = false;
    return moved;
}

bool ReaderScreen::take_marks_changed()
{
    const bool changed = marks_changed_;
    marks_changed_ = false;
    return changed;
}

void ReaderScreen::set_marks(std::vector<uint32_t> marks, bool room)
{
    marks_ = std::move(marks);
    std::sort(marks_.begin(), marks_.end());
    marks_room_ = room;
}

std::pair<size_t, size_t> ReaderScreen::marks_on_page() const
{
    if (book_ == nullptr) {
        return {0, 0};
    }
    // The page holds [its start, the next page's start).
    const uint32_t start = book_->offset();
    const int next = book_->page() + 1;
    const uint32_t end =
        next < book_->page_count() ? book_->pages()[static_cast<size_t>(next)].offset : UINT32_MAX;
    const auto first = std::lower_bound(marks_.begin(), marks_.end(), start);
    const auto last = std::lower_bound(first, marks_.end(), end);
    return {static_cast<size_t>(first - marks_.begin()), static_cast<size_t>(last - marks_.begin())};
}

bool ReaderScreen::page_marked() const
{
    const auto [first, last] = marks_on_page();
    return first != last;
}

ReaderScreen::Request ReaderScreen::take_request()
{
    const Request request = request_;
    request_ = Request::None;
    return request;
}

int ReaderScreen::chapter_pages() const
{
    const int count = book_ != nullptr ? static_cast<int>(book_->meta().chapters.size()) : 0;
    return std::max(1, (count + kChapterRows - 1) / kChapterRows);
}

int ReaderScreen::mark_pages() const
{
    return std::max(1, (static_cast<int>(marks_.size()) + kChapterRows - 1) / kChapterRows);
}

void ReaderScreen::add_target(HitList &targets, int id, const Rect &on_page) const
{
    targets.add(id, direct_ ? on_page : to_screen(on_page, clockwise_));
}

void ReaderScreen::add_button(Canvas &page, HitList &targets, int id, const Rect &box, const char *label,
                              bool filled) const
{
    draw_button(page, box, label, filled);
    add_target(targets, id, box);
}

void ReaderScreen::render(Canvas &canvas, HitList &targets, Expression face)
{
    if (view_ == View::Library) {
        render_library(canvas, targets, face);
        return;
    }
    if (view_ == View::Busy) {
        render_busy(canvas, face);
        return;
    }
    if (book_ == nullptr) {
        view_ = View::Library;
        render_library(canvas, targets, face);
        return;
    }
    // Portrait: straight onto the canvas, which is the page's own shape.
    // Landscape: onto a page of its own, turned onto the canvas.
    direct_ = canvas.width() == kPageWidth && canvas.height() == kPageHeight;
    if (!direct_ && turned_.size() != gfx::kGrayFrameBytes) {
        turned_.assign(gfx::kGrayFrameBytes, 0xFF);
    }
    Canvas turned(kPageWidth, kPageHeight, direct_ ? canvas.data() : turned_.data());
    Canvas &page = direct_ ? canvas : turned;
    page.clear(Gray::White);
    switch (view_) {
    case View::Page:
        render_page(page, targets);
        break;
    case View::Menu:
        render_menu(page, targets);
        break;
    case View::Chapters:
        render_chapters(page, targets);
        break;
    case View::Marks:
        render_marks(page, targets);
        break;
    default:
        break;
    }
    if (!direct_) {
        canvas.draw_quarter_turned(page, clockwise_);
    }
}

void ReaderScreen::render_library(Canvas &canvas, HitList &targets, Expression face)
{
    // Landscape: the rows with ↑, ↓ and Add books beside them. Portrait (plan
    // §3.16): more rows, with Add books, ↑ and ↓ in a footer row above the tab
    // bar. Add books opens the phone page (the shell handles it).
    const bool portrait = is_portrait(canvas);
    const auto message = [&](const char *title, const char *body, bool look_again, bool add_books) {
        const int x = portrait ? kSide : 330;
        const int dy = portrait ? 260 : 0;
        if (portrait) {
            draw_pip(canvas, canvas.width() / 2, 220, face);
        } else {
            draw_pip(canvas, 170, 232, face);
        }
        canvas.draw_text(x, 140 + dy, title, fonts::ui_sans_bold_40, Gray::Black);
        canvas.draw_wrapped(x, 184 + dy, portrait ? canvas.width() - 2 * kSide : 440, 4, body, fonts::ui_sans_20,
                            Gray::Black);
        if (look_again) {
            const Rect look = {x, 300 + dy, 220, 56};
            draw_button(canvas, look, "Look again", false);
            targets.add(kTargetLibraryLook, look);
        }
        if (add_books) {
            const Rect add = {x + 236, 300 + dy, portrait ? 196 : 210, 56};
            draw_button(canvas, add, "Add books", true);
            targets.add(kTargetLibraryPhone, add);
        }
    };
    switch (shelf_) {
    case Shelf::Looking:
        message("Books", "Looking at the card...", false, false);
        return;
    case Shelf::NoCard:
        message("No card", "Books live on a microSD card in Pip, in a folder called pip/books.", true, false);
        return;
    case Shelf::Empty:
        message("No books yet",
                note_.empty() ? "Send .epub or .txt books from your phone with Add books, or copy them into "
                                "pip/books on the card."
                              : note_.c_str(),
                true, true);
        return;
    case Shelf::Ready:
        break;
    }
    const int count = static_cast<int>(books_.size());
    const int footer = tab_top(canvas) - 16 - 56;  // portrait's ↑ and ↓
    const int note_room = note_.empty() ? 0 : 36;
    library_rows_ = portrait ? std::clamp((footer - 10 - note_room - kLibraryTop) / kLibraryRowHeight, 1, kMaxLibraryRows)
                             : kLibraryRows;
    const int pages = std::max(1, (count + library_rows_ - 1) / library_rows_);
    library_page_ = std::clamp(library_page_, 0, pages - 1);
    const int text_right = portrait ? canvas.width() - 16 : 612;  // landscape: ↑, ↓ and Add books to the right
    for (int row = 0; row < library_rows_; ++row) {
        const int index = library_page_ * library_rows_ + row;
        if (index >= count) {
            break;
        }
        const LibraryEntry &entry = books_[static_cast<size_t>(index)];
        const int y = kLibraryTop + row * kLibraryRowHeight;
        const Rect box = {16, y, text_right - 4, kLibraryRowHeight - 4};
        if (entry.open) {
            canvas.fill_round_rect(box, 10, Gray::Black);
        } else if (row > 0) {
            canvas.fill_rect({28, y - 3, text_right - 40, 1}, Gray::Black);
        }
        // The cover in black and white, so the library keeps its quick
        // partial refreshes (a gray one would flash each time).
        const Rect cover = {26, y, kCoverW, kCoverH};
        if (!entry.cover.empty()) {
            canvas.fill_rect(cover, Gray::White);
            gfx::draw_gray(canvas, entry.cover, cover, gfx::Tones::Two);
        } else {
            draw_plain_cover(canvas, cover, entry.title.c_str(), entry.author.c_str());
        }
        const int text_x = cover.right() + 14;
        const Gray ink = entry.open ? Gray::White : Gray::Black;
        const std::string title = fit_text(entry.title, fonts::ui_sans_bold_22, text_right - 12 - text_x);
        canvas.draw_text(text_x, y + 30, title.c_str(), fonts::ui_sans_bold_22, ink);
        char status[24];
        if (entry.open) {
            std::snprintf(status, sizeof(status), "Open, %d%%", std::max(entry.percent, 0));
        } else if (entry.percent >= 0) {
            std::snprintf(status, sizeof(status), "%d%% read", entry.percent);
        } else {
            std::snprintf(status, sizeof(status), "New");
        }
        const int status_width = gfx::text_width(fonts::ui_sans_20, status);
        canvas.draw_text(text_right - 12 - status_width, y + 60, status, fonts::ui_sans_20, ink);
        const std::string author = fit_text(entry.author, fonts::ui_sans_20, text_right - 36 - status_width - text_x);
        canvas.draw_text(text_x, y + 60, author.c_str(), fonts::ui_sans_20, ink);
        targets.add(kTargetLibraryRow + row, box);
    }
    const Rect add = portrait ? Rect{kSide, footer, 168, 56} : Rect{628, 300, 156, 60};
    draw_button(canvas, add, "Add books", false);
    targets.add(kTargetLibraryPhone, add);
    if (pages > 1) {
        const Rect down = portrait ? Rect{canvas.width() - kSide - 84, footer, 84, 56} : Rect{700, 196, 84, 64};
        const Rect up = portrait ? Rect{down.x - 80 - 84, footer, 84, 56} : Rect{700, 62, 84, 64};
        const Rect middle = portrait ? Rect{up.right(), footer, down.x - up.right(), 56} : Rect{700, 140, 84, 40};
        if (library_page_ > 0) {
            draw_button(canvas, up, "↑", false);
            targets.add(kTargetLibraryUp, up);
        }
        char label[24];
        std::snprintf(label, sizeof(label), "%d/%d", library_page_ + 1, pages);
        draw_text_centered(canvas, middle, portrait ? footer + 36 : 168, label, fonts::ui_sans_20, Gray::Black);
        if (library_page_ < pages - 1) {
            draw_button(canvas, down, "↓", false);
            targets.add(kTargetLibraryDown, down);
        }
    }
    if (!note_.empty()) {
        const std::string line = fit_text(note_, fonts::ui_sans_20, canvas.width() - 2 * kSide);
        canvas.draw_text(24, portrait ? footer - 16 : 396, line.c_str(), fonts::ui_sans_20, Gray::Black);
    }
}

void ReaderScreen::render_busy(Canvas &canvas, Expression face)
{
    draw_message_screen(canvas, face, busy_title_.c_str(), busy_line_.c_str());
}

void ReaderScreen::render_page(Canvas &page, HitList &targets)
{
    books::OpenBook &book = *book_;
    books::draw_page(page, book.current(), book.layout());

    // The footer: the chapter, a thin bar for how far in, and the page number.
    const int baseline = kPageHeight - 14;
    char number[32];
    std::snprintf(number, sizeof(number), "%d / %d", book.page() + 1, book.page_count());
    const int number_width = gfx::text_width(fonts::ui_sans_20, number);
    page.draw_text(kPageWidth - kSide - number_width, baseline, number, fonts::ui_sans_20, Gray::Black);
    const int chapter = book.chapter();
    if (chapter >= 0) {
        const std::string title = fit_text(book.meta().chapters[static_cast<size_t>(chapter)].title,
                                           fonts::ui_sans_20, kPageWidth - 2 * kSide - number_width - 20);
        page.draw_text(kSide, baseline, title.c_str(), fonts::ui_sans_20, Gray::Black);
    }
    const int track = kPageWidth - 2 * kSide;
    const int done = book.page_count() > 1 ? track * book.page() / (book.page_count() - 1) : track;
    page.fill_rect({kSide, kPageHeight - 37, track, 1}, Gray::Black);
    page.fill_rect({kSide, kPageHeight - 39, std::max(done, 3), 5}, Gray::Black);

    // A bookmarked page: a ribbon in the top margin, above the text's right end.
    if (page_marked()) {
        constexpr int kRibbonW = 20;
        constexpr int kRibbonH = 22;  // the text starts 24 px down
        constexpr int kNotch = 7;
        const int x = kPageWidth - kSide - kRibbonW;
        page.fill_rect({x, 0, kRibbonW, kRibbonH}, Gray::Black);
        for (int row = 0; row < kNotch; ++row) {
            const int half = (kNotch - row) * kRibbonW / (2 * kNotch);
            page.fill_rect({x + kRibbonW / 2 - half, kRibbonH - 1 - row, 2 * half, 1}, Gray::White);
        }
    }

    add_target(targets, kTargetReaderMenu, {0, 0, kPageWidth, kMenuZone});
    add_target(targets, kTargetReaderPrevious, {0, kMenuZone, kPreviousZone, kPageHeight - kMenuZone});
    add_target(targets, kTargetReaderNext,
               {kPreviousZone, kMenuZone, kPageWidth - kPreviousZone, kPageHeight - kMenuZone});
}

void ReaderScreen::render_menu(Canvas &page, HitList &targets)
{
    books::OpenBook &book = *book_;
    const books::BookMeta &meta = book.meta();
    const int width = kPageWidth - 2 * kSide;
    const int lines = page.draw_wrapped(kSide, 52, width, 2, meta.title.c_str(), fonts::ui_sans_bold_22, Gray::Black);
    int y = 52 + lines * 30;
    if (!meta.author.empty()) {
        const std::string author = fit_text(meta.author, fonts::ui_sans_20, width);
        page.draw_text(kSide, y, author.c_str(), fonts::ui_sans_20, Gray::Black);
        y += 30;
    }
    char line[64];
    const int percent = book.page_count() > 1 ? book.page() * 100 / (book.page_count() - 1) : 100;
    std::snprintf(line, sizeof(line), "Page %d of %d, %d%%", book.page() + 1, book.page_count(), percent);
    page.draw_text(kSide, y + 8, line, fonts::ui_sans_20, Gray::Black);
    const int chapter = book.chapter();
    if (chapter >= 0) {
        const std::string title = fit_text(meta.chapters[static_cast<size_t>(chapter)].title, fonts::ui_sans_20, width);
        page.draw_text(kSide, y + 38, title.c_str(), fonts::ui_sans_20, Gray::Black);
    }

    // Back to the book, or there with the page's bookmark added or removed;
    // then the chapters and the bookmarks.
    const int half = (width - 12) / 2;
    const Rect right_half = {kSide + half + 12, 0, half, 64};
    add_button(page, targets, kTargetReaderResume, {kSide, 250, half, 64}, "Back to book", true);
    const Rect mark = {right_half.x, 250, half, 64};
    if (page_marked()) {
        add_button(page, targets, kTargetReaderMark, mark, "Unmark page", false);
    } else if (marks_room_) {
        add_button(page, targets, kTargetReaderMark, mark, "Mark page", false);
    } else {
        draw_text_centered(page, mark, mark.y + 28, "Bookmarks", fonts::ui_sans_20, Gray::Black);
        draw_text_centered(page, mark, mark.y + 52, "are full", fonts::ui_sans_20, Gray::Black);
    }
    if (!meta.chapters.empty()) {
        add_button(page, targets, kTargetReaderChapters, {kSide, 330, half, 64}, "Chapters", false);
        add_button(page, targets, kTargetReaderMarks, {right_half.x, 330, half, 64}, "Bookmarks", false);
    } else {
        add_button(page, targets, kTargetReaderMarks, {kSide, 330, width, 64}, "Bookmarks", false);
    }
    if (size_ > 0) {
        add_button(page, targets, kTargetReaderSmaller, {kSide, 410, 112, 64}, "A-", false);
    }
    if (size_ < kReaderSizes - 1) {
        add_button(page, targets, kTargetReaderLarger, {kPageWidth - kSide - 112, 410, 112, 64}, "A+", false);
    }
    std::snprintf(line, sizeof(line), "Text %d px", reader_size_px(size_));
    draw_text_centered(page, {kSide + 112, 410, width - 224, 64}, 450, line, fonts::ui_sans_20, Gray::Black);
    add_button(page, targets, kTargetReaderTurn, {kSide, 490, width, 64}, "Turn the screen around", false);
    // The library, and the sleep screen showing this book's cover.
    add_button(page, targets, kTargetReaderLibrary, {kSide, 570, half, 64}, "Library", false);
    const Rect cover = {kSide + half + 12, 570, half, 64};
    if (cover_asleep_) {
        draw_text_centered(page, cover, cover.y + 28, "Its cover shows", fonts::ui_sans_20, Gray::Black);
        draw_text_centered(page, cover, cover.y + 52, "while I sleep", fonts::ui_sans_20, Gray::Black);
    } else {
        add_button(page, targets, kTargetReaderSleepCover, cover, "Cover for sleep", false);
    }
    page.draw_wrapped(kSide, 684, width, 3,
                      "Tap a page's right side for the next one, its left side to go back, and its top for "
                      "this menu. Up and Down turn pages too.",
                      fonts::ui_sans_20, Gray::Black);
}

void ReaderScreen::render_chapters(Canvas &page, HitList &targets)
{
    books::OpenBook &book = *book_;
    const std::vector<books::Chapter> &chapters = book.meta().chapters;
    add_button(page, targets, kTargetChapterBack, {kSide, 20, 112, 52}, "Back", false);
    page.draw_text(kSide + 132, 56, "Chapters", fonts::ui_sans_bold_22, Gray::Black);
    const int pages = chapter_pages();
    chapter_page_ = std::clamp(chapter_page_, 0, pages - 1);
    const int current = book.chapter();
    for (int row = 0; row < kChapterRows; ++row) {
        const int index = chapter_page_ * kChapterRows + row;
        if (index >= static_cast<int>(chapters.size())) {
            break;
        }
        const books::Chapter &chapter = chapters[static_cast<size_t>(index)];
        const Rect box = {16, kChapterTop + row * kChapterRowHeight, kPageWidth - 32, kChapterRowHeight - 4};
        const bool here = index == current;
        if (here) {
            page.fill_round_rect(box, 10, Gray::Black);
        }
        const int x = 30 + std::min<int>(chapter.depth, 3) * 22;
        const std::string title = fit_text(chapter.title, fonts::ui_sans_20, box.right() - 12 - x);
        page.draw_text(x, box.y + 33, title.c_str(), fonts::ui_sans_20, here ? Gray::White : Gray::Black);
        add_target(targets, kTargetChapterRow + row, box);
    }
    add_list_footer(page, targets, chapter_page_, pages, kTargetChapterUp, kTargetChapterDown);
}

void ReaderScreen::add_list_footer(Canvas &page, HitList &targets, int list_page, int pages, int up, int down) const
{
    if (pages <= 1) {
        return;
    }
    const int y = kPageHeight - 86;
    if (list_page > 0) {
        add_button(page, targets, up, {kSide, y, 120, 60}, "↑", false);
    }
    if (list_page < pages - 1) {
        add_button(page, targets, down, {kPageWidth - kSide - 120, y, 120, 60}, "↓", false);
    }
    char label[24];
    std::snprintf(label, sizeof(label), "%d/%d", list_page + 1, pages);
    draw_text_centered(page, {kSide + 120, y, kPageWidth - 2 * kSide - 240, 60}, y + 38, label, fonts::ui_sans_20,
                       Gray::Black);
}

void ReaderScreen::render_marks(Canvas &page, HitList &targets)
{
    books::OpenBook &book = *book_;
    add_button(page, targets, kTargetMarkBack, {kSide, 20, 112, 52}, "Back", false);
    page.draw_text(kSide + 132, 56, "Bookmarks", fonts::ui_sans_bold_22, Gray::Black);
    if (marks_.empty()) {
        page.draw_wrapped(kSide, kChapterTop + 34, kPageWidth - 2 * kSide, 4,
                          "No bookmarks yet. To mark the page you're reading, tap Back, then Mark page.",
                          fonts::ui_sans_20, Gray::Black);
        return;
    }
    const int pages = mark_pages();
    mark_page_ = std::clamp(mark_page_, 0, pages - 1);
    const auto [here_first, here_last] = marks_on_page();
    for (int row = 0; row < kChapterRows; ++row) {
        const size_t index = static_cast<size_t>(mark_page_ * kChapterRows + row);
        if (index >= marks_.size()) {
            break;
        }
        const uint32_t mark = marks_[index];
        const Rect box = {16, kChapterTop + row * kChapterRowHeight, kPageWidth - 32, kChapterRowHeight - 4};
        const bool here = index >= here_first && index < here_last;
        const Gray ink = here ? Gray::White : Gray::Black;
        if (here) {
            page.fill_round_rect(box, 10, Gray::Black);
        }
        // Its page in this text size on the right; its chapter on the left.
        char number[32];
        const int at = static_cast<int>(books::page_of(book.pages(), mark)) + 1;
        const int chapter = books::chapter_at(book.meta().chapters, mark);
        if (chapter >= 0) {
            std::snprintf(number, sizeof(number), "p. %d", at);
        } else {
            std::snprintf(number, sizeof(number), "%d / %d", at, book.page_count());
        }
        const int number_width = gfx::text_width(fonts::ui_sans_20, number);
        page.draw_text(box.right() - 14 - number_width, box.y + 33, number, fonts::ui_sans_20, ink);
        const std::string title =
            chapter >= 0 ? book.meta().chapters[static_cast<size_t>(chapter)].title : std::string("Page");
        const std::string fitted = fit_text(title, fonts::ui_sans_20, box.w - number_width - 50);
        page.draw_text(30, box.y + 33, fitted.c_str(), fonts::ui_sans_20, ink);
        add_target(targets, kTargetMarkRow + row, box);
    }
    add_list_footer(page, targets, mark_page_, pages, kTargetMarkUp, kTargetMarkDown);
}

}  // namespace pip::ui
