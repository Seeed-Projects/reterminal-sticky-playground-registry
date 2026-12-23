#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Where the reader is in each book, and its settings: reader.json in Pip's
// own storage, so places survive a card swap or wipe.
namespace pip::books {

struct Place {
    std::string id;          // book_id() of the file
    uint32_t offset = 0;     // into the book text
    uint32_t text_size = 0;  // for "34% read" without opening it
    uint32_t opened = 0;     // when last opened, as ReaderState::clock: newest is largest
    std::vector<uint32_t> marks;  // bookmarks: offsets into the book text, ascending
};

struct ReaderState {
    static constexpr size_t kMaxPlaces = 64;  // past this, the longest-unopened is forgotten
    static constexpr size_t kMaxMarks = 50;   // bookmarks in one book
    // Bookmarks in all books: each is a cJSON node in internal RAM while
    // reader.json is read or written.
    static constexpr size_t kMaxAllMarks = 300;

    uint32_t seq = 0;  // bumped by each save; the newest copy wins
    int size = 1;      // the text size
    bool clockwise = true;
    std::string last;  // the book read last, to open again
    uint32_t clock = 0;
    std::vector<Place> places;
};

const Place *find_place(const ReaderState &state, std::string_view id);
// Records the place in a book (and that it was just read).
void remember(ReaderState &state, std::string_view id, uint32_t offset, uint32_t text_size);
// How far in, 0-100; -1 if the book was never opened.
int percent_read(const ReaderState &state, std::string_view id);

// A book's bookmarks (none if it has no place).
std::vector<uint32_t> marks_of(const ReaderState &state, std::string_view id);
// How many more bookmarks the book can take (0 if it has no place).
size_t marks_room(const ReaderState &state, std::string_view id);
// Replaces a book's bookmarks (it needs a place: remember() first). They're
// sorted, with duplicates and any past the text dropped, then cut to what
// marks_room() allows.
void set_marks(ReaderState &state, std::string_view id, std::vector<uint32_t> marks);

std::string to_json(const ReaderState &state);
bool from_json(std::string_view json, ReaderState &state);
// The newest valid copy (storage::read_copies order); its index, or -1.
int load_newest(const std::vector<std::string> &copies, ReaderState &out);

}  // namespace pip::books
