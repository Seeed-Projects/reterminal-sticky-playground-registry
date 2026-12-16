#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "pip/ui/shell.h"

// The Reader tool's work on the device (Phase 4): the books on the card,
// preparing them once into Pip's book text, page indexes cached on the card,
// and each book's place, kept in Pip's own storage (reader.json).
namespace pip::reader {

// Loads the places and settings, and hands the settings to the shell.
void load(pip::ui::Shell &shell, bool storage_ok);

// Does what the Reader tool asked for. `card` mounts the card if it can and
// says whether it is there; `draw_now` draws the shell at once (for "getting
// ready" frames before slow work).
void service(pip::ui::Shell &shell, const std::function<bool()> &card, const std::function<void()> &draw_now);

// Milliseconds until a place waiting to be saved is due.
uint32_t ms_until_save(uint32_t now_ms);
// 0 while the library page on screen has books whose covers aren't found
// yet (service() finds them one decode at a time), else UINT32_MAX.
uint32_t ms_until_covers(pip::ui::Shell &shell);

// Before close_for_sleep(), with the card still there: when the sleep screen
// shows the book being read, hands the shell its title, how far in, and its
// cover (decoded now the first time, then kept in its cache folder).
void prepare_sleep(pip::ui::Shell &shell);

// Before sleep or a restart: saves the place and closes the book's file, so
// the card can go. The phone page can't use the card after this, and a book
// still arriving from it is dropped.
void close_for_sleep(pip::ui::Shell &shell);

// The card is mounted: the phone page may use it.
void card_ready();

// The phone page's books (pip::net::PageHooks), on the web server's task:
// {"card":true,"books":[{"file","title","author","size","percent","open"}]}
// ("" when the card is busy); a book arriving into pip/books; deleting one
// with its cache. The book being prepared or open on Pip is never touched.
std::string web_books();
bool web_book_upload(const std::string &name, size_t size, int (*receive)(void *, uint8_t *, size_t), void *context,
                     std::string &saved, std::string &problem);
bool web_book_delete(const std::string &name, std::string &problem);

}  // namespace pip::reader
