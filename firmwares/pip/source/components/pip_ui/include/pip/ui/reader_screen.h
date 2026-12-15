#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "pip/books/book.h"
#include "pip/gfx/canvas.h"
#include "pip/gfx/gray_image.h"
#include "pip/input/event.h"
#include "pip/ui/hit.h"
#include "pip/ui/pip_art.h"
#include "pip/ui/refresh.h"

namespace pip::ui {

inline constexpr int kTargetLibraryRow = 1100;  // + the row on the page, 0-9
inline constexpr int kTargetLibraryUp = 1110;
inline constexpr int kTargetLibraryDown = 1111;
inline constexpr int kTargetLibraryLook = 1112;  // look at the card again
inline constexpr int kTargetLibraryPhone = 1113;  // Add books: the phone page (the shell handles it)
inline constexpr int kTargetReaderMenu = 1120;
inline constexpr int kTargetReaderPrevious = 1121;
inline constexpr int kTargetReaderNext = 1122;
inline constexpr int kTargetReaderResume = 1130;
inline constexpr int kTargetReaderChapters = 1131;
inline constexpr int kTargetReaderSmaller = 1132;
inline constexpr int kTargetReaderLarger = 1133;
inline constexpr int kTargetReaderTurn = 1134;  // turn the screen around
inline constexpr int kTargetReaderLibrary = 1135;
inline constexpr int kTargetReaderSleepCover = 1136;  // the sleep screen shows this book (the shell handles it)
inline constexpr int kTargetReaderMark = 1137;        // add or remove the page's bookmark
inline constexpr int kTargetReaderMarks = 1138;       // the bookmarks
inline constexpr int kTargetChapterRow = 1140;  // + the row on the page, 0-10
inline constexpr int kTargetChapterUp = 1160;
inline constexpr int kTargetChapterDown = 1161;
inline constexpr int kTargetChapterBack = 1162;
inline constexpr int kTargetMarkRow = 1170;  // + the row on the page, 0-10
inline constexpr int kTargetMarkUp = 1185;
inline constexpr int kTargetMarkDown = 1186;
inline constexpr int kTargetMarkBack = 1187;
inline constexpr int kTargetReaderFirst = kTargetLibraryRow;
inline constexpr int kTargetReaderLast = kTargetMarkBack;

// A book file on the card, as the library lists it.
struct LibraryEntry {
    std::string file;    // its name in pip/books
    std::string title;   // the book's own, else the file name
    std::string author;
    int percent = -1;    // how far in; -1 never opened
    bool open = false;   // the book on screen when the reader was left
    gfx::GrayView cover; // its thumbnail (kCoverW × kCoverH at most), kept by the caller; empty: a plain cover
};

// The Reader tool (plan §4.4): a library of the books on the card, in
// landscape like the rest of Pip, and the books themselves in portrait: a
// page, its menu and the chapters, drawn upright for someone holding Pip
// turned a quarter, and turned onto the landscape screen. The caller owns
// the open book and does the slow work (looking at the card, preparing a
// book, laying out pages) when asked through take_request().
class ReaderScreen {
public:
    enum class Request : uint8_t {
        None,
        Library,   // the tool opened: close any open book, then Scan
        Scan,      // look for books on the card, then set_shelf()
        Open,      // open chosen(), then opened() or failed()
        Relayout,  // the text size changed: lay out the open book again
        Close,     // back to the library: the caller may close the book
    };
    enum class Shelf : uint8_t { Looking, NoCard, Empty, Ready };

    static constexpr int kLibraryRows = 4;      // a library page in landscape; portrait fits more
    static constexpr int kMaxLibraryRows = 10;  // room for the row targets (1100 up)
    static constexpr int kChapterRows = 11;
    static constexpr int kCoverW = 48;  // a library row's cover
    static constexpr int kCoverH = 72;

    // On opening the tool: always the library, even with a book open (the
    // caller closes it, keeping its place).
    void reset();
    // Back one step. False when the shell should leave the tool.
    bool back();
    RefreshHint activate(int target);
    // A page turn (+1 or -1) from a button or a swipe, while a page is shown.
    RefreshHint turn(int step);
    // What a swipe on the screen means in the book: +1, -1 or 0.
    int swipe_step(input::Kind kind) const;

    // Everything but the library takes the whole screen; the book views turned.
    bool full_screen() const { return view_ != View::Library; }
    bool turned() const { return view_ != View::Library && view_ != View::Busy; }
    bool on_page() const { return view_ == View::Page; }

    void render(gfx::Canvas &canvas, HitList &targets, Expression face);

    // The library.
    void set_shelf(Shelf shelf, std::vector<LibraryEntry> books);
    const LibraryEntry *chosen() const;
    // The books on the library page last drawn (indexes into the shelf), for
    // the caller to find their covers.
    int library_first() const { return library_page_ * library_rows_; }
    int library_rows() const { return library_rows_; }
    // Whether the sleep screen shows the book being read (the menu says so).
    void set_cover_asleep(bool shown) { cover_asleep_ = shown; }
    // While the caller prepares a book or lays it out: Pip says so.
    void set_busy(std::string title, std::string line);
    // The chosen book is open (the caller owns it), or it couldn't be.
    void opened(books::OpenBook *book);
    void failed(std::string line);
    books::OpenBook *book() const { return book_; }
    // After a Close request or a lost card.
    void closed();

    int text_size() const { return size_; }
    bool clockwise() const { return clockwise_; }
    void set_prefs(int size, bool clockwise);
    // Turns the pages the other way to follow the screen's own setting (plan
    // §3.16); take_moved() then reports it, so it's saved.
    void set_clockwise(bool clockwise);

    // The open book's bookmarks (offsets into its text, ascending) and
    // whether another fits; after opened(). closed() forgets them.
    void set_marks(std::vector<uint32_t> marks, bool room);
    const std::vector<uint32_t> &marks() const { return marks_; }
    // Whether the page on screen has a bookmark.
    bool page_marked() const;
    // True once after the page, the text size or the screen's turn changed:
    // the caller saves the place (and the preferences).
    bool take_moved();
    // True once after a bookmark was added or removed: the caller keeps marks().
    bool take_marks_changed();
    Request take_request();

private:
    enum class View : uint8_t { Library, Busy, Page, Menu, Chapters, Marks };

    void render_library(gfx::Canvas &canvas, HitList &targets, Expression face);
    void render_busy(gfx::Canvas &canvas, Expression face);
    void render_page(gfx::Canvas &page, HitList &targets);
    void render_menu(gfx::Canvas &page, HitList &targets);
    void render_chapters(gfx::Canvas &page, HitList &targets);
    void render_marks(gfx::Canvas &page, HitList &targets);
    // ↑, ↓ and "2/5" below a list of chapters or bookmarks.
    void add_list_footer(gfx::Canvas &page, HitList &targets, int list_page, int pages, int up, int down) const;
    // The bookmarks on the page on screen: [first, last) in marks_.
    std::pair<size_t, size_t> marks_on_page() const;
    // Records a target drawn on the turned page, in screen coordinates.
    void add_target(HitList &targets, int id, const gfx::Rect &on_page) const;
    void add_button(gfx::Canvas &page, HitList &targets, int id, const gfx::Rect &box, const char *label,
                    bool filled) const;
    int chapter_pages() const;
    int mark_pages() const;

    View view_ = View::Library;
    Shelf shelf_ = Shelf::Looking;
    std::vector<LibraryEntry> books_;
    int library_page_ = 0;
    int library_rows_ = kLibraryRows;  // rows on the library page last drawn
    // Plan §3.16: on a portrait canvas the book views are drawn straight onto
    // it, upright, with no quarter turn; their targets and swipes are then in
    // the page's own terms.
    bool direct_ = false;
    int chosen_ = -1;
    std::string note_;  // why a book didn't open
    std::string busy_title_;
    std::string busy_line_;
    books::OpenBook *book_ = nullptr;
    int chapter_page_ = 0;
    std::vector<uint32_t> marks_;
    bool marks_room_ = true;
    bool marks_changed_ = false;
    int mark_page_ = 0;
    int size_ = 1;
    bool clockwise_ = true;
    bool moved_ = false;
    bool cover_asleep_ = false;
    Request request_ = Request::None;
    std::vector<uint8_t> turned_;  // the portrait page, 2 bits a pixel
};

}  // namespace pip::ui
