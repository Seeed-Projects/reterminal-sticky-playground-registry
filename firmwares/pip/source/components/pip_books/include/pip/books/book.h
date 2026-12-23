#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "pip/books/flatten.h"
#include "pip/books/inflate.h"
#include "pip/books/io.h"
#include "pip/books/layout.h"

namespace pip::books {

// Bumped when the same book would be turned into different text: cached
// copies made by older firmware are then made again.
inline constexpr int kPrepareVersion = 1;

// What the card keeps about a prepared book (book.json beside its text).
struct BookMeta {
    std::string title;
    std::string author;
    uint32_t text_size = 0;
    uint32_t source_size = 0;  // the book file's size when it was prepared
    std::vector<Chapter> chapters;
};

enum class PrepareResult : uint8_t { Ok, NotABook, Locked, Damaged, TooBig, NoMemory, ReadError, WriteError, Stopped };

const char *prepare_result_name(PrepareResult result);

// (bytes done, bytes in all); returning false stops the work.
using Progress = std::function<bool(uint32_t, uint32_t)>;

// Turns an EPUB into the book text, written to `text`, and fills `meta`. A
// damaged chapter is left out rather than losing the book.
PrepareResult prepare_epub(Source &epub, Inflater &inflater, Sink &text, BookMeta &meta,
                           const Progress &progress = {});
PrepareResult prepare_txt(Source &txt, Sink &text, BookMeta &meta);

// An EPUB's title and author, quickly, for the library.
bool peek_epub(Source &epub, Inflater &inflater, std::string &title, std::string &author);

std::string meta_to_json(const BookMeta &meta);
bool meta_from_json(std::string_view json, BookMeta &meta);  // false for another version

// The page index file: every page's start, for one layout key and text size.
std::string index_to_bytes(const std::vector<Cursor> &pages, uint32_t key, uint32_t text_size);
bool index_from_bytes(std::string_view bytes, uint32_t key, uint32_t text_size, std::vector<Cursor> &pages);

// A book's id, from its file name and size: a fresh copy of the same file
// keeps its place, an edited one starts again. 16 hex digits.
std::string book_id(std::string_view file_name, uint32_t size);

// The name a book sent from the phone page is kept under in pip/books: the
// browser's file name made safe for the card. No folders; characters FAT
// refuses, control characters and broken UTF-8 become "_"; no leading or
// trailing dots and spaces; at most kMaxUploadStem bytes before a lower-case
// ".epub" or ".txt". Empty when it isn't an .epub or .txt file.
inline constexpr size_t kMaxUploadStem = 100;
std::string upload_name(std::string_view name);

// The chapter holding `offset`: the last one starting at or before it, or -1.
int chapter_at(const std::vector<Chapter> &chapters, uint32_t offset);

// A prepared book open for reading: its text on the card, its page index, and
// the page on screen, laid out when asked for.
class OpenBook {
public:
    static constexpr size_t kWindowBytes = 32 * 1024;

    OpenBook(Source &text, BookMeta meta, const PageSpec &spec);

    const BookMeta &meta() const { return meta_; }
    const Layout &layout() const { return *layout_; }
    TextWindow &window() { return window_; }

    // A new text size or page shape. The page index must be set again.
    void set_spec(const PageSpec &spec);
    // The page index for the current layout (cached, or from paginate()).
    void set_pages(std::vector<Cursor> pages);
    const std::vector<Cursor> &pages() const { return pages_; }

    int page_count() const { return static_cast<int>(pages_.size()); }
    int page() const { return page_; }
    void go_to_page(int page);
    // The page holding `offset` (a saved place, a chapter's start).
    void go_to_offset(uint32_t offset);
    uint32_t offset() const;  // where the page on screen starts
    int chapter() const;      // the page's chapter, or -1
    const Page &current();

private:
    TextWindow window_;
    BookMeta meta_;
    std::unique_ptr<Layout> layout_;
    std::vector<Cursor> pages_;
    int page_ = 0;
    uint32_t anchor_ = 0;  // the place the reader chose, kept across new layouts
    Page laid_out_;
    int laid_out_page_ = -1;
};

}  // namespace pip::books
