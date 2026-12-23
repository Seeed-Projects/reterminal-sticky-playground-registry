#include "reader.h"

#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pip/books/book.h"
#include "pip/books/cover.h"
#include "pip/books/places.h"
#include "pip/gfx/gray_image.h"
#include "pip/storage/storage.h"
#include "pip/ui/reader_fonts.h"

namespace pip::reader {
namespace {

using pip::ui::ReaderScreen;

constexpr char kTag[] = "reader";
constexpr char kRecord[] = "reader.json";
constexpr char kBooksDir[] = "/sdcard/pip/books";
constexpr char kCacheDir[] = "/sdcard/pip/cache";
constexpr size_t kBounceBytes = 4096;   // internal DMA RAM between the card and PSRAM
constexpr size_t kWriteBytes = 8192;
constexpr uint32_t kSaveQuietMs = 5000;  // a place is saved once page turns pause...
constexpr uint32_t kSaveMaxMs = 60000;   // ...or after this long at most
constexpr size_t kMaxBooks = 200;
constexpr uint32_t kYieldBytes = 64 * 1024;
constexpr char kUploadTemp[] = "/sdcard/pip/books/.upload.part";  // hidden from the library
constexpr size_t kUploadChunk = 16 * 1024;
constexpr uint32_t kWebWaitMs = 5000;  // the phone page waits this long for the card
constexpr char kOpenOnPip[] = "That book is open in Pip's Reader. Go back to the library on Pip, then try again.";
constexpr char kNoCard[] = "Pip's microSD card isn't in, or isn't ready yet.";
constexpr char kBusy[] = "Pip is busy with its card. Try again in a moment.";
// Covers, in each book's cache folder (the 1 is the cover version: a later
// firmware that decodes more kinds bumps it, and looks again).
constexpr char kThumbFile[] = "/thumb1.g8";   // the library's
constexpr char kCoverFile[] = "/cover1.g8";   // the sleep screen's, made when it's first needed
constexpr char kNoCoverFile[] = "/nocover1";  // there's none Pip can show (it says why)
// The sleep screen's cover, kept the size it's drawn upright. (Firmware
// before November 13, 2026 kept it to fit 480 × 800: read_gray() turns that
// down as too big, and it's made again.)
constexpr int kCoverBoxW = pip::ui::kBookSleepCoverW;
constexpr int kCoverBoxH = pip::ui::kBookSleepCoverH;
constexpr int kThumbSlots = 24;  // thumbnails kept in PSRAM, the least lately shown going first
constexpr size_t kThumbBytes = ReaderScreen::kCoverW * ReaderScreen::kCoverH;

struct Shelved {
    std::string file;
    uint32_t size = 0;
    std::string id;
    std::string title;
    std::string author;
    bool no_cover = false;  // looked: none to show (this session; nocover1 keeps it)
};

bool s_storage_ok = false;
books::ReaderState s_state;
bool s_unsaved = false;
uint32_t s_first_unsaved = 0;
uint32_t s_last_change = 0;
std::vector<Shelved> s_shelf;
bool s_card_seen = false;

// The phone page works on the books from the web server's task. Between the
// two tasks, s_files_lock covers the book files: the web side adds, replaces
// and deletes them only under it, never the one this task uses (s_busy_file:
// a book being prepared or open), and this task looks into a book file only
// under it or while it is s_busy_file.
SemaphoreHandle_t s_files_lock = nullptr;
bool s_card_ok = false;    // under the lock: mounted, and not about to go
std::string s_busy_file;   // under the lock
FILE *s_upload = nullptr;  // under the lock: a book arriving (kUploadTemp)
struct WebBook {
    std::string file;
    uint32_t size = 0;
    std::string title;
    std::string author;
    int percent = -1;
};
std::vector<WebBook> s_web_shelf;  // under the lock: what the last scan found
std::atomic<bool> s_shelf_changed{false};

// The library's thumbnails, by book id, in one PSRAM block.
struct ThumbSlot {
    std::string id;
    int width = 0;
    int height = 0;
    uint32_t used = 0;  // when last shown, as s_thumb_clock
};
uint8_t *s_thumbs = nullptr;  // kThumbSlots × kThumbBytes
ThumbSlot s_slots[kThumbSlots];
uint32_t s_thumb_clock = 0;
// The sleep screen's book: kept until render_sleep().
std::string s_sleep_title;
std::string s_sleep_author;
gfx::GrayImage s_sleep_cover;

struct FilesLock {
    bool held;
    explicit FilesLock(TickType_t wait = portMAX_DELAY)
        : held(s_files_lock != nullptr && xSemaphoreTake(s_files_lock, wait) == pdTRUE)
    {
    }
    ~FilesLock()
    {
        if (held) {
            xSemaphoreGive(s_files_lock);
        }
    }
    FilesLock(const FilesLock &) = delete;
    FilesLock &operator=(const FilesLock &) = delete;
};

// The card's file names ignore case (ASCII letters, at least).
bool same_file(const std::string &a, const std::string &b)
{
    return !a.empty() && strcasecmp(a.c_str(), b.c_str()) == 0;
}

// Times what passes through, for the log: where slow card work goes.
class TimedSource : public books::Source {
public:
    explicit TimedSource(books::Source &inner) : inner_(inner) {}
    uint32_t size() const override { return inner_.size(); }
    size_t read(uint32_t offset, void *out, size_t len) override
    {
        const int64_t start = esp_timer_get_time();
        const size_t n = inner_.read(offset, out, len);
        us += esp_timer_get_time() - start;
        bytes += n;
        return n;
    }
    int64_t us = 0;
    uint64_t bytes = 0;

private:
    books::Source &inner_;
};

class TimedSink : public books::Sink {
public:
    explicit TimedSink(books::Sink &next) : next_(next) {}
    bool write(const void *data, size_t len) override
    {
        const int64_t start = esp_timer_get_time();
        const bool ok = next_.write(data, len);
        us += esp_timer_get_time() - start;
        return ok;
    }
    int64_t us = 0;

private:
    books::Sink &next_;
};

void publish_shelf();

// The open book: its text on the card, read through internal RAM.
FILE *s_text = nullptr;
uint8_t *s_bounce = nullptr;
std::unique_ptr<books::FileSource> s_file;
std::unique_ptr<TimedSource> s_source;
std::unique_ptr<books::OpenBook> s_book;
std::string s_book_id;

uint32_t now_ms()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

// Hands each piece on, letting other tasks run now and then: preparing a book
// keeps this task busy for seconds.
class YieldingSink : public books::Sink {
public:
    explicit YieldingSink(books::Sink &next) : next_(next) {}
    bool write(const void *data, size_t len) override
    {
        since_ += static_cast<uint32_t>(len);
        if (since_ >= kYieldBytes) {
            since_ = 0;
            vTaskDelay(1);
        }
        return next_.write(data, len);
    }

private:
    books::Sink &next_;
    uint32_t since_ = 0;
};

struct Buffer {
    explicit Buffer(size_t size)
        : data(static_cast<uint8_t *>(heap_caps_malloc(size, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA)))
    {
    }
    ~Buffer() { heap_caps_free(data); }
    Buffer(const Buffer &) = delete;
    Buffer &operator=(const Buffer &) = delete;
    uint8_t *data;
};

std::string cache_dir(const std::string &id)
{
    return std::string(kCacheDir) + "/" + id;
}

std::string book_path(const std::string &file)
{
    return std::string(kBooksDir) + "/" + file;
}

bool has_extension(const std::string &name, const char *ext)
{
    const size_t n = std::strlen(ext);
    if (name.size() <= n) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        char c = name[name.size() - n + i];
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c != ext[i]) {
            return false;
        }
    }
    return true;
}

// "moby_dick.epub" as "moby dick".
std::string pretty_name(const std::string &file)
{
    std::string name = file.substr(0, file.rfind('.'));
    std::replace(name.begin(), name.end(), '_', ' ');
    return name;
}

long file_size(const std::string &path)
{
    struct stat st;
    return stat(path.c_str(), &st) == 0 ? static_cast<long>(st.st_size) : -1;
}

bool read_file(const std::string &path, std::string &out, size_t limit)
{
    FILE *f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        return false;
    }
    out.clear();
    char chunk[512];
    size_t got;
    bool ok = true;
    while ((got = std::fread(chunk, 1, sizeof(chunk), f)) > 0) {
        if (out.size() + got > limit) {
            ok = false;
            break;
        }
        out.append(chunk, got);
    }
    std::fclose(f);
    return ok;
}

// Writes a small file whole, through a temporary name.
bool write_file(const std::string &path, const std::string &data)
{
    const std::string tmp = path + ".tmp";
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (f == nullptr) {
        return false;
    }
    const bool written = std::fwrite(data.data(), 1, data.size(), f) == data.size();
    const bool closed = std::fclose(f) == 0;
    if (!written || !closed) {
        std::remove(tmp.c_str());
        return false;
    }
    std::remove(path.c_str());
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

bool load_meta(const std::string &dir, books::BookMeta &meta)
{
    std::string json;
    return read_file(dir + "/book.json", json, 1024 * 1024) && books::meta_from_json(json, meta);
}

// A .g8 cover no bigger than max_w × max_h, read in whole sectors through
// internal RAM (pip::books::FileSource).
bool read_gray(const std::string &path, int max_w, int max_h, gfx::GrayImage &out)
{
    out = gfx::GrayImage{};
    FILE *f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) {
        return false;
    }
    std::setvbuf(f, nullptr, _IONBF, 0);
    Buffer bounce(kBounceBytes);
    bool ok = bounce.data != nullptr;
    if (ok) {
        books::FileSource source(f, bounce.data, kBounceBytes);
        uint8_t header[gfx::kGrayHeaderBytes];
        int width = 0;
        int height = 0;
        ok = source.read(0, header, sizeof(header)) == sizeof(header) &&
             gfx::parse_gray_header(header, sizeof(header), width, height) && width <= max_w && height <= max_h &&
             source.size() == gfx::kGrayHeaderBytes + static_cast<uint32_t>(width) * height;
        if (ok) {
            const size_t bytes = static_cast<size_t>(width) * height;
            out.width = width;
            out.height = height;
            out.pixels.resize(bytes);
            ok = source.read(gfx::kGrayHeaderBytes, out.pixels.data(), bytes) == bytes;
        }
    }
    std::fclose(f);
    if (!ok) {
        out = gfx::GrayImage{};
    }
    return ok;
}

// Writes a .g8 cover whole, through internal RAM and a temporary name.
bool write_gray(const std::string &path, const gfx::GrayImage &image)
{
    Buffer buffer(kWriteBytes);
    if (buffer.data == nullptr) {
        return false;
    }
    const std::string tmp = path + ".tmp";
    FILE *f = std::fopen(tmp.c_str(), "wb");
    if (f == nullptr) {
        return false;
    }
    std::setvbuf(f, nullptr, _IONBF, 0);
    books::FileSink sink(f, buffer.data, kWriteBytes);
    const std::string header = gfx::gray_to_bytes({image.width, image.height, {}});
    const bool written = sink.write(header.data(), header.size()) &&
                         sink.write(image.pixels.data(), image.pixels.size()) && sink.flush();
    const bool closed = std::fclose(f) == 0;
    if (!written || !closed) {
        std::remove(tmp.c_str());
        return false;
    }
    std::remove(path.c_str());
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

ThumbSlot *slot_of(const std::string &id)
{
    for (ThumbSlot &slot : s_slots) {
        if (!slot.id.empty() && slot.id == id) {
            return &slot;
        }
    }
    return nullptr;
}

uint8_t *slot_pixels(const ThumbSlot &slot)
{
    return s_thumbs + static_cast<size_t>(&slot - s_slots) * kThumbBytes;
}

// Keeps a thumbnail in the slot shown least lately.
void keep_thumb(const std::string &id, const gfx::GrayImage &image)
{
    ThumbSlot *slot = slot_of(id);
    if (slot == nullptr) {
        slot = &s_slots[0];
        for (ThumbSlot &each : s_slots) {
            if (each.id.empty() || each.used < slot->used) {
                slot = &each;
                if (each.id.empty()) {
                    break;
                }
            }
        }
    }
    slot->id = id;
    slot->width = image.width;
    slot->height = image.height;
    slot->used = ++s_thumb_clock;
    std::memcpy(slot_pixels(*slot), image.pixels.data(), image.pixels.size());
}

// Decodes a book's cover to fit box_w × box_h and keeps it at `path` in its
// cache folder. When the book has none Pip can show, says so in nocover1, so
// it isn't looked for again. Under the files lock, with the card there.
books::CoverResult make_cover(const Shelved &book, int box_w, int box_h, const std::string &path,
                              gfx::GrayImage &out)
{
    out = gfx::GrayImage{};
    const std::string dir = cache_dir(book.id);
    const int64_t start = esp_timer_get_time();
    books::CoverResult result = books::CoverResult::NoCover;
    std::string image;
    if (has_extension(book.file, ".epub")) {
        if (file_size(book_path(book.file)) != static_cast<long>(book.size)) {
            return books::CoverResult::ReadError;  // it changed: the next scan sees to it
        }
        FILE *f = std::fopen(book_path(book.file).c_str(), "rb");
        Buffer bounce(kBounceBytes);
        if (f == nullptr || bounce.data == nullptr) {
            result = books::CoverResult::ReadError;
        } else {
            std::setvbuf(f, nullptr, _IONBF, 0);
            books::FileSource source(f, bounce.data, kBounceBytes);
            books::Inflater inflater;
            result = books::read_cover(source, inflater, image);
        }
        if (f != nullptr) {
            std::fclose(f);
        }
    }
    const int64_t found = esp_timer_get_time();
    if (result == books::CoverResult::Ok) {
        result = books::decode_cover(image, box_w, box_h, out);
    }
    const int64_t decoded = esp_timer_get_time();
    mkdir(kCacheDir, 0775);
    mkdir(dir.c_str(), 0775);
    if (result == books::CoverResult::Ok) {
        if (!write_gray(dir + path, out)) {
            ESP_LOGW(kTag, "couldn't keep a cover");
        }
    } else if (result != books::CoverResult::NoMemory && result != books::CoverResult::ReadError) {
        write_file(dir + kNoCoverFile, books::cover_result_name(result));
    }
    ESP_LOGI(kTag, "cover: %s, %dx%d from a %u-byte picture; finding %" PRId64 " ms, decoding %" PRId64
                   " ms, keeping %" PRId64 " ms; PSRAM free %u",
             books::cover_result_name(result), out.width, out.height, static_cast<unsigned>(image.size()),
             (found - start) / 1000, (decoded - found) / 1000, (esp_timer_get_time() - decoded) / 1000,
             static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    return result;
}

void mark_unsaved()
{
    if (!s_unsaved) {
        s_unsaved = true;
        s_first_unsaved = now_ms();
    }
    s_last_change = now_ms();
}

void save(const char *why)
{
    if (!s_storage_ok) {
        return;
    }
    ++s_state.seq;
    const esp_err_t result = pip::storage::write_atomic(kRecord, books::to_json(s_state));
    ESP_LOGI(kTag, "saved places seq=%" PRIu32 " (%s): %s", s_state.seq, why, esp_err_to_name(result));
    if (result == ESP_OK) {
        s_unsaved = false;
    }
    publish_shelf();  // how far in, for the phone page
}

void note_place()
{
    if (s_book) {
        books::remember(s_state, s_book_id, s_book->offset(), s_book->meta().text_size);
        mark_unsaved();
    }
}

void close_book()
{
    note_place();
    s_book.reset();
    s_source.reset();
    s_file.reset();
    if (s_text != nullptr) {
        std::fclose(s_text);
        s_text = nullptr;
    }
    s_book_id.clear();
    FilesLock lock;
    s_busy_file.clear();
}

// The library's titles and places, for the phone page.
void publish_shelf()
{
    std::vector<WebBook> shelf;
    shelf.reserve(s_shelf.size());
    for (const Shelved &book : s_shelf) {
        shelf.push_back({book.file, book.size, book.title, book.author, books::percent_read(s_state, book.id)});
    }
    FilesLock lock;
    s_web_shelf = std::move(shelf);
}

// Deletes a book's cache folder: its text, book.json and page indexes.
void remove_cache(const std::string &id)
{
    const std::string dir = cache_dir(id);
    std::vector<std::string> names;
    if (DIR *d = opendir(dir.c_str())) {
        while (dirent *entry = readdir(d)) {
            if (std::strcmp(entry->d_name, ".") != 0 && std::strcmp(entry->d_name, "..") != 0) {
                names.emplace_back(entry->d_name);
            }
        }
        closedir(d);
    }
    for (const std::string &name : names) {
        std::remove((dir + "/" + name).c_str());
    }
    rmdir(dir.c_str());
}

// A book file's name in pip/books.
bool is_book_name(const std::string &name)
{
    return !name.empty() && name[0] != '.' && name.find_first_of("/\\") == std::string::npos &&
           (has_extension(name, ".epub") || has_extension(name, ".txt"));
}

std::vector<pip::ui::LibraryEntry> entries()
{
    std::vector<pip::ui::LibraryEntry> out;
    out.reserve(s_shelf.size());
    for (const Shelved &book : s_shelf) {
        pip::ui::LibraryEntry entry;
        entry.file = book.file;
        entry.title = book.title;
        entry.author = book.author;
        entry.percent = books::percent_read(s_state, book.id);
        entry.open = !s_book_id.empty() && book.id == s_book_id;
        if (const ThumbSlot *slot = slot_of(book.id)) {
            entry.cover = {slot_pixels(*slot), slot->width, slot->height};
        }
        out.push_back(std::move(entry));
    }
    return out;
}

// Looks at pip/books on the card. Titles come from books already prepared,
// else from the EPUB's own package, else from the file name.
ReaderScreen::Shelf scan(bool card)
{
    s_shelf.clear();
    if (!card) {
        return ReaderScreen::Shelf::NoCard;
    }
    mkdir(kBooksDir, 0775);
    mkdir(kCacheDir, 0775);
    DIR *dir = opendir(kBooksDir);
    if (dir == nullptr) {
        return ReaderScreen::Shelf::NoCard;
    }
    const int64_t start = esp_timer_get_time();
    std::unique_ptr<books::Inflater> inflater;
    Buffer bounce(kBounceBytes);
    while (dirent *entry = readdir(dir)) {
        const std::string name = entry->d_name;
        if (!is_book_name(name)) {
            continue;  // also macOS's "._" companions and an upload arriving
        }
        if (s_shelf.size() >= kMaxBooks) {
            break;
        }
        FilesLock lock;  // the phone page may be replacing or deleting it
        const long size = file_size(book_path(name));
        if (size <= 0) {
            continue;
        }
        Shelved book;
        book.file = name;
        book.size = static_cast<uint32_t>(size);
        book.id = books::book_id(name, book.size);
        books::BookMeta meta;
        if (load_meta(cache_dir(book.id), meta) && meta.source_size == book.size) {
            book.title = meta.title;
            book.author = meta.author;
        } else if (has_extension(name, ".epub") && bounce.data != nullptr) {
            if (!inflater) {
                inflater = std::make_unique<books::Inflater>();
            }
            FILE *f = std::fopen(book_path(name).c_str(), "rb");
            if (f != nullptr) {
                std::setvbuf(f, nullptr, _IONBF, 0);
                books::FileSource source(f, bounce.data, kBounceBytes);
                books::peek_epub(source, *inflater, book.title, book.author);
                std::fclose(f);
            }
        }
        if (book.title.empty()) {
            book.title = pretty_name(name);
        }
        s_shelf.push_back(std::move(book));
    }
    closedir(dir);
    // Books read lately first, newest first; then the rest by title.
    std::sort(s_shelf.begin(), s_shelf.end(), [](const Shelved &a, const Shelved &b) {
        const books::Place *pa = books::find_place(s_state, a.id);
        const books::Place *pb = books::find_place(s_state, b.id);
        if ((pa != nullptr) != (pb != nullptr)) {
            return pa != nullptr;
        }
        if (pa != nullptr && pa->opened != pb->opened) {
            return pa->opened > pb->opened;
        }
        return strcasecmp(a.title.c_str(), b.title.c_str()) < 0;
    });
    ESP_LOGI(kTag, "library: %u books (%" PRId64 " ms)", static_cast<unsigned>(s_shelf.size()),
             (esp_timer_get_time() - start) / 1000);
    publish_shelf();
    return s_shelf.empty() ? ReaderScreen::Shelf::Empty : ReaderScreen::Shelf::Ready;
}

const char *problem_line(books::PrepareResult result)
{
    switch (result) {
    case books::PrepareResult::Locked:
        return "That book is locked (DRM), so I can't read it. Books from Project Gutenberg or Standard Ebooks work.";
    case books::PrepareResult::NotABook:
        return "I couldn't find any text in that file.";
    case books::PrepareResult::Damaged:
        return "That file looks damaged. Try copying it to the card again.";
    case books::PrepareResult::TooBig:
        return "That book is too big for me.";
    case books::PrepareResult::NoMemory:
        return "I ran out of memory getting that book ready.";
    case books::PrepareResult::ReadError:
    case books::PrepareResult::WriteError:
        return "The card didn't read or write properly. Is it full?";
    default:
        return "Something went wrong getting that book ready.";
    }
}

// Turns a book into Pip's book text on the card: text.pt and book.json in its
// cache folder.
books::PrepareResult prepare(const Shelved &book, const std::string &dir, books::BookMeta &meta)
{
    Buffer in_bounce(kBounceBytes);
    Buffer out_buffer(kWriteBytes);
    if (in_bounce.data == nullptr || out_buffer.data == nullptr) {
        return books::PrepareResult::NoMemory;
    }
    FILE *in = std::fopen(book_path(book.file).c_str(), "rb");
    if (in == nullptr) {
        return books::PrepareResult::ReadError;
    }
    std::setvbuf(in, nullptr, _IONBF, 0);
    const std::string tmp = dir + "/text.tmp";
    FILE *out = std::fopen(tmp.c_str(), "wb");
    if (out == nullptr) {
        std::fclose(in);
        return books::PrepareResult::WriteError;
    }
    std::setvbuf(out, nullptr, _IONBF, 0);
    books::FileSource file_source(in, in_bounce.data, kBounceBytes);
    TimedSource source(file_source);
    books::FileSink sink(out, out_buffer.data, kWriteBytes);
    TimedSink timed_sink(sink);
    YieldingSink yielding(timed_sink);
    books::PrepareResult result;
    if (has_extension(book.file, ".txt")) {
        result = books::prepare_txt(source, yielding, meta);
    } else {
        books::Inflater inflater;
        result = books::prepare_epub(source, inflater, yielding, meta, [](uint32_t, uint32_t) {
            vTaskDelay(1);
            return true;
        });
    }
    const int64_t flush_start = esp_timer_get_time();
    if (result == books::PrepareResult::Ok && !sink.flush()) {
        result = books::PrepareResult::WriteError;
    }
    timed_sink.us += esp_timer_get_time() - flush_start;
    ESP_LOGI(kTag, "preparing: card reads %" PRId64 " ms (%" PRIu64 " bytes in %" PRIu32 " reads), writes %" PRId64
                   " ms (%" PRIu32 " bytes)",
             source.us / 1000, source.bytes, file_source.file_reads(), timed_sink.us / 1000, sink.written());
    const bool closed = std::fclose(out) == 0;
    std::fclose(in);
    if (result == books::PrepareResult::Ok && !closed) {
        result = books::PrepareResult::WriteError;
    }
    if (result != books::PrepareResult::Ok) {
        std::remove(tmp.c_str());
        return result;
    }
    if (meta.title.empty()) {
        meta.title = book.title;
    }
    const std::string text = dir + "/text.pt";
    std::remove(text.c_str());
    if (std::rename(tmp.c_str(), text.c_str()) != 0 || !write_file(dir + "/book.json", books::meta_to_json(meta))) {
        return books::PrepareResult::WriteError;
    }
    return result;
}

std::string index_path(const std::string &dir, uint32_t key)
{
    char name[24];
    std::snprintf(name, sizeof(name), "/p%08" PRIx32 ".bin", key);
    return dir + name;
}

// The open book's pages for its current layout: from the card, else laid out
// now (Pip says so first) and kept.
void lay_out(ReaderScreen &reader, const std::function<void()> &draw_now)
{
    const std::string dir = cache_dir(s_book_id);
    const uint32_t key = s_book->layout().key();
    const uint32_t text_size = s_book->meta().text_size;
    std::string bytes;
    std::vector<books::Cursor> pages;
    if (read_file(index_path(dir, key), bytes, 4 * 1024 * 1024) &&
        books::index_from_bytes(bytes, key, text_size, pages)) {
        s_book->set_pages(std::move(pages));
        return;
    }
    reader.set_busy("Laying out...", "Working out where the pages break, for this text size. I'll remember it.");
    draw_now();
    const int64_t start = esp_timer_get_time();
    const int64_t read_before = s_source->us;
    const uint64_t bytes_before = s_source->bytes;
    const uint32_t reads_before = s_file->file_reads();
    pages = books::paginate(s_book->window(), s_book->layout(), [](uint32_t) {
        vTaskDelay(1);
        return true;
    });
    ESP_LOGI(kTag, "laid out %u pages in %" PRId64 " ms; card reads %" PRId64 " ms (%" PRIu64 " bytes in %" PRIu32
                   " reads)",
             static_cast<unsigned>(pages.size()), (esp_timer_get_time() - start) / 1000,
             (s_source->us - read_before) / 1000, s_source->bytes - bytes_before, s_file->file_reads() - reads_before);
    if (!pages.empty() && !write_file(index_path(dir, key), books::index_to_bytes(pages, key, text_size))) {
        ESP_LOGW(kTag, "couldn't keep the page index");
    }
    s_book->set_pages(std::move(pages));
}

void open(ReaderScreen &reader, const Shelved &book, const std::function<void()> &draw_now)
{
    close_book();
    {
        FilesLock lock;
        s_busy_file = book.file;  // the phone page leaves it alone now
    }
    if (file_size(book_path(book.file)) != static_cast<long>(book.size)) {
        close_book();
        s_shelf_changed = true;
        reader.failed("That book changed on the card, or went. Pick it again.");
        return;
    }
    const std::string dir = cache_dir(book.id);
    mkdir(kCacheDir, 0775);
    mkdir(dir.c_str(), 0775);
    books::BookMeta meta;
    const bool prepared = load_meta(dir, meta) && meta.source_size == book.size &&
                          file_size(dir + "/text.pt") == static_cast<long>(meta.text_size);
    if (!prepared) {
        reader.set_busy("Getting ready...",
                        "Turning \"" + book.title + "\" into pages I can read. This happens once for each book.");
        draw_now();
        const int64_t start = esp_timer_get_time();
        const books::PrepareResult result = prepare(book, dir, meta);
        ESP_LOGI(kTag, "prepared a book: %s, %" PRIu32 " bytes of text from %" PRIu32 ", %u chapters (%" PRId64 " ms)",
                 books::prepare_result_name(result), meta.text_size, book.size,
                 static_cast<unsigned>(meta.chapters.size()), (esp_timer_get_time() - start) / 1000);
        if (result != books::PrepareResult::Ok) {
            close_book();
            reader.failed(problem_line(result));
            return;
        }
    }
    if (s_bounce == nullptr) {
        s_bounce = static_cast<uint8_t *>(heap_caps_malloc(kBounceBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    }
    s_text = std::fopen((dir + "/text.pt").c_str(), "rb");
    if (s_text == nullptr || s_bounce == nullptr) {
        if (s_text != nullptr) {
            std::fclose(s_text);
            s_text = nullptr;
        }
        close_book();
        reader.failed("The card didn't read properly.");
        return;
    }
    std::setvbuf(s_text, nullptr, _IONBF, 0);
    s_file = std::make_unique<books::FileSource>(s_text, s_bounce, kBounceBytes);
    s_source = std::make_unique<TimedSource>(*s_file);
    s_book_id = book.id;
    s_book = std::make_unique<books::OpenBook>(*s_source, std::move(meta), pip::ui::reader_spec(reader.text_size()));
    lay_out(reader, draw_now);
    if (const books::Place *place = books::find_place(s_state, book.id)) {
        s_book->go_to_offset(place->offset);
    }
    note_place();
    reader.opened(s_book.get());
    reader.set_marks(books::marks_of(s_state, book.id), books::marks_room(s_state, book.id) > 0);
    ESP_LOGI(kTag, "opened a book: page %d of %d, %u bookmarks", s_book->page() + 1, s_book->page_count(),
             static_cast<unsigned>(reader.marks().size()));
}

const Shelved *shelved(const std::string &file)
{
    for (const Shelved &book : s_shelf) {
        if (book.file == file) {
            return &book;
        }
    }
    return nullptr;
}

const Shelved *shelved_id(const std::string &id)
{
    for (const Shelved &book : s_shelf) {
        if (book.id == id) {
            return &book;
        }
    }
    return nullptr;
}

// The library page on screen, with its books' thumbnails to find.
bool library_showing(pip::ui::Shell &shell)
{
    const ReaderScreen *reader = shell.reader();
    return reader != nullptr && shell.reader_open() && !reader->full_screen() && s_thumbs != nullptr &&
           !s_shelf.empty();
}

template <typename Each>
void each_shown(pip::ui::Shell &shell, Each each)
{
    const ReaderScreen &reader = *shell.reader();
    const size_t first = static_cast<size_t>(std::max(reader.library_first(), 0));
    const size_t last = std::min(s_shelf.size(), first + static_cast<size_t>(std::max(reader.library_rows(), 0)));
    for (size_t i = first; i < last; ++i) {
        if (!each(s_shelf[i])) {
            break;
        }
    }
}

bool wants_thumb(const Shelved &book)
{
    return !book.no_cover && slot_of(book.id) == nullptr;
}

// Thumbnails for the library page on screen: kept ones at once, else from the
// card, else decoded from the book, one decode a pass (each takes a moment;
// the main loop comes straight back for the next while ms_until_covers() is 0).
void find_covers(pip::ui::Shell &shell, ReaderScreen &reader)
{
    if (s_thumbs == nullptr) {
        s_thumbs = static_cast<uint8_t *>(heap_caps_malloc(kThumbSlots * kThumbBytes, MALLOC_CAP_SPIRAM));
    }
    if (!library_showing(shell)) {
        return;
    }
    bool kept = false;
    each_shown(shell, [&](Shelved &book) {
        if (ThumbSlot *slot = slot_of(book.id)) {
            slot->used = ++s_thumb_clock;
            return true;
        }
        if (book.no_cover) {
            return true;
        }
        FilesLock lock;  // the phone page may be deleting it
        if (!s_card_ok) {
            book.no_cover = true;  // until the next look at the card
            return true;
        }
        const std::string dir = cache_dir(book.id);
        gfx::GrayImage image;
        if (read_gray(dir + kThumbFile, ReaderScreen::kCoverW, ReaderScreen::kCoverH, image)) {
            keep_thumb(book.id, image);
            kept = true;
            return true;
        }
        if (file_size(dir + kNoCoverFile) >= 0) {
            book.no_cover = true;
            return true;
        }
        if (make_cover(book, ReaderScreen::kCoverW, ReaderScreen::kCoverH, kThumbFile, image) ==
            books::CoverResult::Ok) {
            keep_thumb(book.id, image);
            kept = true;
        } else {
            book.no_cover = true;
        }
        return false;  // one decode a pass
    });
    if (kept) {
        reader.set_shelf(ReaderScreen::Shelf::Ready, entries());
        shell.reader_updated(pip::ui::RefreshHint::Small);
    }
}

}  // namespace

void load(pip::ui::Shell &shell, bool storage_ok)
{
    if (s_files_lock == nullptr) {
        s_files_lock = xSemaphoreCreateMutex();
    }
    s_storage_ok = storage_ok;
    if (storage_ok && books::load_newest(pip::storage::read_copies(kRecord), s_state) >= 0) {
        ESP_LOGI(kTag, "loaded places seq=%" PRIu32 ": %u books", s_state.seq,
                 static_cast<unsigned>(s_state.places.size()));
    }
    if (ReaderScreen *reader = shell.reader()) {
        reader->set_prefs(s_state.size, s_state.clockwise);
    }
}

void service(pip::ui::Shell &shell, const std::function<bool()> &card, const std::function<void()> &draw_now)
{
    ReaderScreen *reader = shell.reader();
    if (reader == nullptr) {
        return;
    }
    if (reader->take_moved()) {
        s_state.size = reader->text_size();
        s_state.clockwise = reader->clockwise();
        note_place();
        mark_unsaved();
    }
    if (reader->take_marks_changed() && s_book) {
        // Kept with the book's place; the screen learns whether another fits.
        books::set_marks(s_state, s_book_id, reader->marks());
        reader->set_marks(books::marks_of(s_state, s_book_id), books::marks_room(s_state, s_book_id) > 0);
        ESP_LOGI(kTag, "bookmarks: %u in this book", static_cast<unsigned>(reader->marks().size()));
        mark_unsaved();
    }
    ReaderScreen::Request request = shell.take_reader_request();
    // Books came or went through the phone page: the library on screen
    // catches up. (Opening the tool always looks again.)
    const bool caught_up = request == ReaderScreen::Request::None && s_shelf_changed && shell.reader_open() &&
                           !reader->full_screen();
    if (caught_up) {
        request = ReaderScreen::Request::Scan;
    }
    switch (request) {
    case ReaderScreen::Request::Library:
    case ReaderScreen::Request::Scan: {
        // The tool opens on the library, never straight into a book (the
        // user's choice, 2026-11-13). A book left open closes; its place is
        // kept, and choosing it again opens it there.
        if (request == ReaderScreen::Request::Library && s_book) {
            close_book();
            reader->closed();
        }
        if (!caught_up) {
            draw_now();  // "Looking at the card..."
        }
        s_shelf_changed = false;
        const ReaderScreen::Shelf shelf = scan(card());
        s_card_seen = shelf != ReaderScreen::Shelf::NoCard;
        reader->set_shelf(shelf, entries());
        shell.reader_updated();
        break;
    }
    case ReaderScreen::Request::Open:
        if (const pip::ui::LibraryEntry *entry = reader->chosen()) {
            if (const Shelved *book = shelved(entry->file)) {
                const Shelved copy = *book;
                open(*reader, copy, draw_now);
                reader->set_shelf(ReaderScreen::Shelf::Ready, entries());
            }
        }
        shell.reader_updated();
        break;
    case ReaderScreen::Request::Relayout:
        if (s_book) {
            s_book->set_spec(pip::ui::reader_spec(reader->text_size()));
            lay_out(*reader, draw_now);
            reader->opened(s_book.get());
            reader->set_shelf(ReaderScreen::Shelf::Ready, entries());
            ESP_LOGI(kTag, "text size %d: page %d of %d", reader->text_size(), s_book->page() + 1,
                     s_book->page_count());
        }
        shell.reader_updated();
        break;
    case ReaderScreen::Request::Close:
        close_book();
        reader->closed();
        reader->set_shelf(s_shelf.empty() ? (s_card_seen ? ReaderScreen::Shelf::Empty : ReaderScreen::Shelf::NoCard)
                                          : ReaderScreen::Shelf::Ready,
                          entries());
        shell.reader_updated();
        break;
    case ReaderScreen::Request::None:
        break;
    }
    find_covers(shell, *reader);
    if (s_unsaved && (static_cast<int32_t>(now_ms() - (s_last_change + kSaveQuietMs)) >= 0 ||
                      static_cast<int32_t>(now_ms() - (s_first_unsaved + kSaveMaxMs)) >= 0)) {
        save("reading");
    }
}

uint32_t ms_until_covers(pip::ui::Shell &shell)
{
    bool wanted = false;
    if (library_showing(shell)) {
        each_shown(shell, [&](const Shelved &book) {
            wanted = wants_thumb(book);
            return !wanted;
        });
    }
    return wanted ? 0 : UINT32_MAX;
}

void prepare_sleep(pip::ui::Shell &shell)
{
    shell.set_sleep_book(nullptr);
    s_sleep_cover = gfx::GrayImage{};
    if (shell.screen().sleep != pip::state::SleepShow::Book || s_state.last.empty()) {
        return;
    }
    const int64_t start = esp_timer_get_time();
    const std::string id = s_state.last;
    const std::string dir = cache_dir(id);
    books::BookMeta meta;
    bool have = false;
    bool made = false;
    {
        FilesLock lock;
        if (!s_card_ok || !load_meta(dir, meta)) {
            ESP_LOGW(kTag, "the sleep screen's book isn't on the card: snoozing Pip instead");
            return;
        }
        have = read_gray(dir + kCoverFile, kCoverBoxW, kCoverBoxH, s_sleep_cover);
    }
    if (!have && file_size(dir + kNoCoverFile) < 0) {
        // Made now, once for each book: its file is on the shelf.
        if (shelved_id(id) == nullptr) {
            scan(true);
        }
        if (const Shelved *book = shelved_id(id)) {
            const Shelved copy = *book;
            FilesLock lock;
            if (s_card_ok) {
                made = true;
                have = make_cover(copy, kCoverBoxW, kCoverBoxH, kCoverFile, s_sleep_cover) == books::CoverResult::Ok;
            }
        }
    }
    s_sleep_title = meta.title;
    s_sleep_author = meta.author;
    pip::ui::BookSleep book;
    book.title = s_sleep_title.c_str();
    book.author = s_sleep_author.c_str();
    book.percent = books::percent_read(s_state, id);
    if (have) {
        book.cover = gfx::view_of(s_sleep_cover);
    }
    shell.set_sleep_book(&book);
    ESP_LOGI(kTag, "sleep screen: the book's %s cover (%s, %" PRId64 " ms)", have ? "own" : "plain",
             made ? "made now" : "kept", (esp_timer_get_time() - start) / 1000);
}

uint32_t ms_until_save(uint32_t now)
{
    if (!s_unsaved) {
        return UINT32_MAX;
    }
    const auto until = [now](uint32_t at) { return static_cast<int32_t>(at - now) > 0 ? at - now : 0; };
    return std::min(until(s_last_change + kSaveQuietMs), until(s_first_unsaved + kSaveMaxMs));
}

void close_for_sleep(pip::ui::Shell &shell)
{
    {
        // The phone page stops using the card; a book still arriving is dropped.
        FilesLock lock;
        s_card_ok = false;
        if (s_upload != nullptr) {
            std::fclose(s_upload);
            s_upload = nullptr;
            std::remove(kUploadTemp);
            ESP_LOGW(kTag, "a book from the phone page was still arriving: dropped");
        }
    }
    close_book();
    if (ReaderScreen *reader = shell.reader()) {
        reader->closed();
    }
    if (s_unsaved) {
        save("sleep");
    }
}

void card_ready()
{
    FilesLock lock;
    s_card_ok = true;
}

std::string web_books()
{
    struct Row {
        WebBook book;
        bool open = false;
    };
    std::vector<Row> rows;
    {
        FilesLock lock(pdMS_TO_TICKS(kWebWaitMs));
        if (!lock.held) {
            return std::string();
        }
        if (!s_card_ok) {
            return "{\"card\":false,\"books\":[]}";
        }
        if (DIR *dir = opendir(kBooksDir)) {
            while (dirent *entry = readdir(dir)) {
                const std::string name = entry->d_name;
                if (!is_book_name(name) || rows.size() >= kMaxBooks) {
                    continue;
                }
                const long size = file_size(book_path(name));
                if (size <= 0) {
                    continue;
                }
                Row row;
                row.book.file = name;
                row.book.size = static_cast<uint32_t>(size);
                for (const WebBook &known : s_web_shelf) {
                    if (known.file == name && known.size == row.book.size) {
                        row.book = known;
                    }
                }
                if (row.book.title.empty()) {
                    row.book.title = pretty_name(name);  // until the Reader looks at it
                }
                row.open = same_file(name, s_busy_file);
                rows.push_back(std::move(row));
            }
            closedir(dir);
        }
    }
    std::sort(rows.begin(), rows.end(),
              [](const Row &a, const Row &b) { return strcasecmp(a.book.title.c_str(), b.book.title.c_str()) < 0; });
    cJSON *root = cJSON_CreateObject();
    cJSON_AddBoolToObject(root, "card", true);
    cJSON *list = cJSON_AddArrayToObject(root, "books");
    for (const Row &row : rows) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "file", row.book.file.c_str());
        cJSON_AddStringToObject(item, "title", row.book.title.c_str());
        cJSON_AddStringToObject(item, "author", row.book.author.c_str());
        cJSON_AddNumberToObject(item, "size", row.book.size);
        cJSON_AddNumberToObject(item, "percent", row.book.percent);
        cJSON_AddBoolToObject(item, "open", row.open);
        cJSON_AddItemToArray(list, item);
    }
    char *text = cJSON_PrintUnformatted(root);
    std::string json = text != nullptr ? text : std::string();
    cJSON_free(text);
    cJSON_Delete(root);
    return json;
}

bool web_book_upload(const std::string &name, size_t size, int (*receive)(void *, uint8_t *, size_t), void *context,
                     std::string &saved, std::string &problem)
{
    saved = books::upload_name(name);
    if (saved.empty()) {
        problem = "Pip reads EPUB and TXT books only.";
        return false;
    }
    Buffer buffer(kUploadChunk);
    if (buffer.data == nullptr) {
        problem = "Pip is short of memory just now. Try again.";
        return false;
    }
    {
        FilesLock lock(pdMS_TO_TICKS(kWebWaitMs));
        if (!lock.held || !s_card_ok) {
            problem = lock.held ? kNoCard : kBusy;
            return false;
        }
        if (same_file(saved, s_busy_file)) {
            problem = kOpenOnPip;
            return false;
        }
        mkdir(kBooksDir, 0775);
        s_upload = std::fopen(kUploadTemp, "wb");
        if (s_upload == nullptr) {
            problem = "Pip couldn't write to its card.";
            return false;
        }
        std::setvbuf(s_upload, nullptr, _IONBF, 0);  // whole chunks straight from internal RAM
    }
    const int64_t start = esp_timer_get_time();
    int64_t writing_us = 0;
    size_t received = 0;
    while (problem.empty() && received < size) {
        const size_t want = std::min(kUploadChunk, size - received);
        size_t filled = 0;
        while (filled < want) {
            const int n = receive(context, buffer.data + filled, want - filled);
            if (n <= 0) {
                break;
            }
            filled += static_cast<size_t>(n);
        }
        const int64_t write_start = esp_timer_get_time();
        FilesLock lock;
        if (s_upload == nullptr) {
            problem = "Pip went to sleep, so it didn't keep the book.";  // close_for_sleep() removed the file
            return false;
        }
        if (filled > 0 && std::fwrite(buffer.data, 1, filled, s_upload) != filled) {
            problem = "Pip couldn't write the book to its card. Is the card full?";
        } else if (filled < want) {
            problem = "The upload stopped, so Pip didn't keep the book.";
        }
        writing_us += esp_timer_get_time() - write_start;
        received += filled;
    }
    FilesLock lock;
    if (s_upload == nullptr) {
        problem = "Pip went to sleep, so it didn't keep the book.";
        return false;
    }
    const bool closed = std::fclose(s_upload) == 0;
    s_upload = nullptr;
    if (problem.empty() && !closed) {
        problem = "Pip couldn't write the book to its card. Is the card full?";
    }
    if (problem.empty() && same_file(saved, s_busy_file)) {
        problem = kOpenOnPip;  // opened while it arrived
    }
    if (!problem.empty()) {
        std::remove(kUploadTemp);
        return false;
    }
    // An older copy goes, with its cache: the new one is prepared afresh.
    bool replaced = false;
    if (DIR *dir = opendir(kBooksDir)) {
        std::string old;
        while (dirent *entry = readdir(dir)) {
            if (same_file(entry->d_name, saved)) {
                old = entry->d_name;
            }
        }
        closedir(dir);
        const long old_size = old.empty() ? -1 : file_size(book_path(old));
        if (old_size >= 0) {
            std::remove(book_path(old).c_str());
            remove_cache(books::book_id(old, static_cast<uint32_t>(old_size)));
            replaced = true;
        }
    }
    const std::string target = book_path(saved);
    if (!replaced && file_size(target) >= 0) {
        std::remove(target.c_str());  // the same name in other letters the card treats alike
        replaced = true;
    }
    if (std::rename(kUploadTemp, target.c_str()) != 0) {
        std::remove(kUploadTemp);
        problem = "Pip couldn't keep the book on its card.";
        return false;
    }
    s_shelf_changed = true;
    const int64_t ms = (esp_timer_get_time() - start) / 1000;
    ESP_LOGI(kTag, "a book arrived from the phone page: %u bytes in %" PRId64 " ms (writing %" PRId64 " ms)%s",
             static_cast<unsigned>(size), ms, writing_us / 1000, replaced ? ", replacing a copy" : "");
    return true;
}

bool web_book_delete(const std::string &name, std::string &problem)
{
    FilesLock lock(pdMS_TO_TICKS(kWebWaitMs));
    if (!lock.held || !s_card_ok) {
        problem = lock.held ? kNoCard : kBusy;
        return false;
    }
    const long size = is_book_name(name) ? file_size(book_path(name)) : -1;
    if (size < 0) {
        problem = "That book isn't on Pip's card any more.";
        return false;
    }
    if (same_file(name, s_busy_file)) {
        problem = kOpenOnPip;
        return false;
    }
    if (std::remove(book_path(name).c_str()) != 0) {
        problem = "Pip couldn't delete it from the card.";
        return false;
    }
    remove_cache(books::book_id(name, static_cast<uint32_t>(size)));
    s_shelf_changed = true;
    ESP_LOGI(kTag, "a book was deleted from the phone page");
    return true;
}

}  // namespace pip::reader
