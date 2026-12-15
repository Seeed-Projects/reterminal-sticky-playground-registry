#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Notes and lists (docs/ARCHITECTURE_PLAN.md §4.1): one JSON record on
// `userdata`, edited on the device (ticking items off) and from the phone page
// (everything else). Voice capture will add to the same record later.
// Host-buildable; uses cJSON (bundled with ESP-IDF).
namespace pip::notes {

inline constexpr int kVersion = 1;
inline constexpr size_t kMaxEntries = 64;
inline constexpr size_t kMaxItems = 200;      // per list
inline constexpr size_t kMaxTotalItems = 1000;  // in all lists together
inline constexpr size_t kMaxTitleBytes = 60;
inline constexpr size_t kMaxItemBytes = 120;
inline constexpr size_t kMaxBodyBytes = 4000;

enum class Kind : uint8_t { List, Note };

struct Item {
    uint32_t id = 0;
    std::string text;
    bool done = false;
};

struct Entry {
    uint32_t id = 0;
    Kind kind = Kind::List;
    std::string title;
    std::string body;         // notes only
    std::vector<Item> items;  // lists only
    int64_t updated_at = 0;   // epoch seconds; 0 when the clock was unknown
};

struct Book {
    uint32_t seq = 0;  // increases with every change; loading prefers the highest valid copy
    uint32_t next_id = 1;
    std::vector<Entry> entries;  // oldest first; screens show the newest first
};

std::string to_json(const Book &book);

// Parses and validates one stored copy. Text is cleaned and cut to the
// limits, duplicate or zero ids are dropped, and entries or items beyond the
// limits are ignored. Returns false for malformed JSON or an unknown version.
bool from_json(const std::string &json, Book &book);

// The valid copy with the highest seq (see pip::state::load_newest).
int load_newest(const std::vector<std::string> &copies, Book &book);

// --- Edits ------------------------------------------------------------------------

enum class Op : uint8_t { AddList, AddNote, Rename, SetBody, AddItems, SetItem, RemoveItem, RemoveEntry, ClearDone };

struct Edit {
    Op op = Op::AddList;
    uint32_t entry = 0;
    uint32_t item = 0;
    std::string title;      // AddList, AddNote, Rename
    std::string text;       // SetBody and AddNote: the body; AddItems: one item per line; SetItem: new text
    bool has_text = false;  // SetItem: change the text
    int done = -1;          // SetItem: -1 leaves it, 0 or 1 sets it
};

// Reads an edit sent by the phone page, e.g.
//   {"op":"add_items","entry":3,"text":"milk\neggs"}
//   {"op":"set_item","entry":3,"item":7,"done":true}
// False for anything malformed or unknown.
bool parse_edit(const std::string &json, Edit &edit);

// Applies an edit and bumps seq. Returns false, changing nothing, when it
// refers to something missing, adds nothing, or would pass a limit. *created
// gets a new entry's id.
bool apply(Book &book, const Edit &edit, int64_t now, uint32_t *created = nullptr);

// --- Helpers ----------------------------------------------------------------------

// Valid UTF-8 without control characters (invalid bytes become '?'), trimmed,
// cut at a character boundary to max_bytes. Newlines survive only when
// multiline; otherwise they and tabs become spaces.
std::string clean(const std::string &text, size_t max_bytes, bool multiline);

const Entry *find(const Book &book, uint32_t id);
size_t open_items(const Entry &entry);  // items not ticked off

}  // namespace pip::notes
