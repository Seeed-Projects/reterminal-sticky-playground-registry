#include "pip/books/book.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <limits>

#include "cJSON.h"
#include "pip/books/epub.h"
#include "pip/books/xml.h"
#include "pip/books/zip.h"

namespace pip::books {
namespace {

constexpr uint32_t kMaxDocument = 16 * 1024 * 1024;  // one chapter, inflated
constexpr uint32_t kMaxText = 64 * 1024 * 1024;      // the whole book text
constexpr uint32_t kUnset = std::numeric_limits<uint32_t>::max();
constexpr char kIndexMagic[4] = {'P', 'I', 'P', 'X'};
constexpr uint16_t kIndexVersion = 1;
constexpr size_t kIndexHeader = 20;
constexpr size_t kIndexEntry = 5;

// Feeds a document to the XML reader as it is inflated.
class FeedSink : public Sink {
public:
    FeedSink(XmlParser &parser, const Flattener &flattener) : parser_(parser), flattener_(flattener) {}
    bool write(const void *data, size_t len) override
    {
        parser_.feed(static_cast<const char *>(data), len);
        return !flattener_.failed();
    }

private:
    XmlParser &parser_;
    const Flattener &flattener_;
};

void put_u32(std::string &out, uint32_t v)
{
    for (int i = 0; i < 4; ++i) {
        out.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
    }
}

uint32_t get_u32(const char *p)
{
    uint32_t v = 0;
    for (int i = 3; i >= 0; --i) {
        v = (v << 8) | static_cast<uint8_t>(p[i]);
    }
    return v;
}

}  // namespace

const char *prepare_result_name(PrepareResult result)
{
    switch (result) {
    case PrepareResult::Ok:
        return "ok";
    case PrepareResult::NotABook:
        return "not a book";
    case PrepareResult::Locked:
        return "locked";
    case PrepareResult::Damaged:
        return "damaged";
    case PrepareResult::TooBig:
        return "too big";
    case PrepareResult::NoMemory:
        return "no memory";
    case PrepareResult::ReadError:
        return "read error";
    case PrepareResult::WriteError:
        return "write error";
    case PrepareResult::Stopped:
        return "stopped";
    }
    return "?";
}

PrepareResult prepare_epub(Source &epub, Inflater &inflater, Sink &text, BookMeta &meta, const Progress &progress)
{
    meta = BookMeta{};
    meta.source_size = epub.size();
    if (!inflater.ready()) {
        return PrepareResult::NoMemory;
    }
    Zip zip;
    switch (zip.open(epub)) {
    case Zip::Error::None:
        break;
    case Zip::Error::ReadError:
        return PrepareResult::ReadError;
    case Zip::Error::NoMemory:
        return PrepareResult::NoMemory;
    default:
        return PrepareResult::NotABook;
    }
    EpubInfo info;
    switch (read_epub(zip, inflater, info, true)) {
    case EpubError::None:
        break;
    case EpubError::Locked:
        return PrepareResult::Locked;
    case EpubError::ReadError:
        return PrepareResult::ReadError;
    case EpubError::NoMemory:
        return PrepareResult::NoMemory;
    case EpubError::TooBig:
        return PrepareResult::TooBig;
    case EpubError::Damaged:
        return PrepareResult::Damaged;
    default:
        return PrepareResult::NotABook;
    }
    meta.title = info.title;
    meta.author = info.author;

    CountingSink counted(text, kMaxText);
    Flattener flattener(counted);
    std::vector<uint32_t> offsets(info.toc.size(), kUnset);
    std::vector<uint32_t> document_start(info.spine.size(), kUnset);
    uint32_t total = 0;
    for (const std::string &path : info.spine) {
        if (const ZipEntry *entry = zip.find(path)) {
            total += std::min(entry->size, kMaxDocument);
        }
    }
    uint32_t done = 0;
    for (size_t d = 0; d < info.spine.size(); ++d) {
        const ZipEntry *entry = zip.find(info.spine[d]);
        if (entry == nullptr) {
            continue;
        }
        flattener.begin_document();
        document_start[d] = flattener.written();
        std::vector<Flattener::Anchor> anchors;
        for (size_t t = 0; t < info.toc.size(); ++t) {
            if (info.toc[t].path != info.spine[d] || offsets[t] != kUnset) {
                continue;
            }
            if (info.toc[t].fragment.empty()) {
                offsets[t] = document_start[d];
            } else {
                anchors.push_back({info.toc[t].fragment, &offsets[t]});
            }
        }
        flattener.set_anchors(std::move(anchors));
        XmlParser parser(flattener);
        FeedSink feed(parser, flattener);
        const Zip::Error error = zip.extract(*entry, inflater, feed, kMaxDocument);
        parser.finish();
        flattener.end_document();
        if (flattener.failed()) {
            return counted.over_limit() ? PrepareResult::TooBig : PrepareResult::WriteError;
        }
        if (error == Zip::Error::ReadError) {
            return PrepareResult::ReadError;
        }
        if (error == Zip::Error::NoMemory) {
            return PrepareResult::NoMemory;
        }
        // Damaged or too big: keep what came out of it, and go on.
        done += std::min(entry->size, kMaxDocument);
        if (progress && !progress(done, total)) {
            return PrepareResult::Stopped;
        }
    }
    if (counted.count() == 0) {
        return PrepareResult::NotABook;
    }
    meta.text_size = counted.count();

    for (size_t t = 0; t < info.toc.size(); ++t) {
        uint32_t offset = offsets[t];
        if (offset == kUnset) {
            // The id wasn't found: the start of its document, if it is read at all.
            for (size_t d = 0; d < info.spine.size(); ++d) {
                if (info.spine[d] == info.toc[t].path) {
                    offset = document_start[d];
                    break;
                }
            }
        }
        if (offset != kUnset) {
            meta.chapters.push_back({info.toc[t].label, std::min(offset, meta.text_size - 1), info.toc[t].depth});
        }
    }
    if (meta.chapters.empty()) {
        meta.chapters = flattener.headings();
    }
    std::stable_sort(meta.chapters.begin(), meta.chapters.end(),
                     [](const Chapter &a, const Chapter &b) { return a.offset < b.offset; });
    return PrepareResult::Ok;
}

PrepareResult prepare_txt(Source &txt, Sink &text, BookMeta &meta)
{
    meta = BookMeta{};
    meta.source_size = txt.size();
    CountingSink counted(text, kMaxText);
    if (!flatten_txt(txt, counted, meta.chapters, meta.title, meta.author)) {
        return counted.over_limit() ? PrepareResult::TooBig : PrepareResult::WriteError;
    }
    if (counted.count() == 0) {
        return PrepareResult::NotABook;
    }
    meta.text_size = counted.count();
    return PrepareResult::Ok;
}

bool peek_epub(Source &epub, Inflater &inflater, std::string &title, std::string &author)
{
    Zip zip;
    if (zip.open(epub) != Zip::Error::None) {
        return false;
    }
    EpubInfo info;
    const EpubError error = read_epub(zip, inflater, info, false);
    if (error != EpubError::None && error != EpubError::Locked) {
        return false;
    }
    title = info.title;
    author = info.author;
    return true;
}

std::string meta_to_json(const BookMeta &meta)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", kPrepareVersion);
    cJSON_AddStringToObject(root, "title", meta.title.c_str());
    cJSON_AddStringToObject(root, "author", meta.author.c_str());
    cJSON_AddNumberToObject(root, "text", meta.text_size);
    cJSON_AddNumberToObject(root, "source", meta.source_size);
    cJSON *chapters = cJSON_AddArrayToObject(root, "chapters");
    for (const Chapter &c : meta.chapters) {
        cJSON *item = cJSON_CreateArray();
        cJSON_AddItemToArray(item, cJSON_CreateString(c.title.c_str()));
        cJSON_AddItemToArray(item, cJSON_CreateNumber(c.offset));
        cJSON_AddItemToArray(item, cJSON_CreateNumber(c.depth));
        cJSON_AddItemToArray(chapters, item);
    }
    char *printed = cJSON_PrintUnformatted(root);
    std::string out = printed != nullptr ? printed : "";
    cJSON_free(printed);
    cJSON_Delete(root);
    return out;
}

bool meta_from_json(std::string_view json, BookMeta &meta)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    if (root == nullptr) {
        return false;
    }
    bool ok = false;
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(root, "v");
    const cJSON *text = cJSON_GetObjectItemCaseSensitive(root, "text");
    if (cJSON_IsNumber(v) && v->valueint == kPrepareVersion && cJSON_IsNumber(text) && text->valuedouble >= 1) {
        meta = BookMeta{};
        const cJSON *title = cJSON_GetObjectItemCaseSensitive(root, "title");
        const cJSON *author = cJSON_GetObjectItemCaseSensitive(root, "author");
        const cJSON *source = cJSON_GetObjectItemCaseSensitive(root, "source");
        meta.title = cJSON_IsString(title) ? title->valuestring : "";
        meta.author = cJSON_IsString(author) ? author->valuestring : "";
        meta.text_size = static_cast<uint32_t>(text->valuedouble);
        meta.source_size = cJSON_IsNumber(source) ? static_cast<uint32_t>(source->valuedouble) : 0;
        const cJSON *chapters = cJSON_GetObjectItemCaseSensitive(root, "chapters");
        const cJSON *item = nullptr;
        cJSON_ArrayForEach(item, chapters)
        {
            const cJSON *name = cJSON_GetArrayItem(item, 0);
            const cJSON *offset = cJSON_GetArrayItem(item, 1);
            const cJSON *depth = cJSON_GetArrayItem(item, 2);
            if (cJSON_IsString(name) && cJSON_IsNumber(offset) && offset->valuedouble >= 0 &&
                offset->valuedouble < meta.text_size) {
                meta.chapters.push_back({name->valuestring, static_cast<uint32_t>(offset->valuedouble),
                                         static_cast<uint8_t>(cJSON_IsNumber(depth) ? depth->valueint : 0)});
            }
        }
        ok = true;
    }
    cJSON_Delete(root);
    return ok;
}

std::string index_to_bytes(const std::vector<Cursor> &pages, uint32_t key, uint32_t text_size)
{
    std::string out(kIndexMagic, 4);
    out.push_back(static_cast<char>(kIndexVersion & 0xFF));
    out.push_back(static_cast<char>(kIndexVersion >> 8));
    out.push_back(0);
    out.push_back(0);
    put_u32(out, key);
    put_u32(out, text_size);
    put_u32(out, static_cast<uint32_t>(pages.size()));
    out.reserve(kIndexHeader + pages.size() * kIndexEntry);
    for (const Cursor &c : pages) {
        put_u32(out, c.offset);
        out.push_back(static_cast<char>(c.state));
    }
    return out;
}

bool index_from_bytes(std::string_view bytes, uint32_t key, uint32_t text_size, std::vector<Cursor> &pages)
{
    if (bytes.size() < kIndexHeader || std::memcmp(bytes.data(), kIndexMagic, 4) != 0) {
        return false;
    }
    const uint16_t version = static_cast<uint16_t>(static_cast<uint8_t>(bytes[4]) | (static_cast<uint8_t>(bytes[5]) << 8));
    const uint32_t count = get_u32(bytes.data() + 16);
    if (version != kIndexVersion || get_u32(bytes.data() + 8) != key || get_u32(bytes.data() + 12) != text_size ||
        count == 0 || bytes.size() != kIndexHeader + static_cast<size_t>(count) * kIndexEntry) {
        return false;
    }
    std::vector<Cursor> out;
    out.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const char *p = bytes.data() + kIndexHeader + static_cast<size_t>(i) * kIndexEntry;
        const Cursor c{get_u32(p), static_cast<uint8_t>(p[4])};
        if (c.offset >= text_size || (!out.empty() && c.offset <= out.back().offset) || (out.empty() && c.offset != 0)) {
            return false;
        }
        out.push_back(c);
    }
    pages = std::move(out);
    return true;
}

std::string book_id(std::string_view file_name, uint32_t size)
{
    uint64_t hash = 14695981039346656037ull;
    const auto mix = [&](const void *data, size_t len) {
        const auto *b = static_cast<const uint8_t *>(data);
        for (size_t i = 0; i < len; ++i) {
            hash = (hash ^ b[i]) * 1099511628211ull;
        }
    };
    mix(file_name.data(), file_name.size());
    const uint8_t size_bytes[4] = {static_cast<uint8_t>(size), static_cast<uint8_t>(size >> 8),
                                   static_cast<uint8_t>(size >> 16), static_cast<uint8_t>(size >> 24)};
    mix(size_bytes, sizeof(size_bytes));
    char out[17];
    std::snprintf(out, sizeof(out), "%08x%08x", static_cast<unsigned>(hash >> 32), static_cast<unsigned>(hash));
    return out;
}

namespace {

// The length of the valid UTF-8 sequence starting at s[i], or 0.
size_t utf8_length(std::string_view s, size_t i)
{
    const auto b = [&](size_t k) { return static_cast<uint8_t>(s[k]); };
    const uint8_t lead = b(i);
    size_t n = 0;
    uint32_t c = 0;
    if (lead < 0x80) {
        return 1;
    } else if (lead >= 0xC2 && lead <= 0xDF) {
        n = 2;
        c = lead & 0x1F;
    } else if (lead >= 0xE0 && lead <= 0xEF) {
        n = 3;
        c = lead & 0x0F;
    } else if (lead >= 0xF0 && lead <= 0xF4) {
        n = 4;
        c = lead & 0x07;
    } else {
        return 0;
    }
    if (i + n > s.size()) {
        return 0;
    }
    for (size_t k = 1; k < n; ++k) {
        if ((b(i + k) & 0xC0) != 0x80) {
            return 0;
        }
        c = (c << 6) | (b(i + k) & 0x3F);
    }
    const bool overlong = (n == 3 && c < 0x800) || (n == 4 && c < 0x10000);
    const bool bad = overlong || (c >= 0xD800 && c <= 0xDFFF) || c > 0x10FFFF;
    return bad ? 0 : n;
}

void trim_dots_and_spaces(std::string &s)
{
    const auto edge = [](char c) { return c == ' ' || c == '.'; };
    while (!s.empty() && edge(s.back())) {
        s.pop_back();
    }
    size_t start = 0;
    while (start < s.size() && edge(s[start])) {
        ++start;
    }
    s.erase(0, start);
}

}  // namespace

std::string upload_name(std::string_view name)
{
    const size_t slash = name.find_last_of("/\\");
    if (slash != std::string_view::npos) {
        name.remove_prefix(slash + 1);
    }
    const size_t dot = name.rfind('.');
    if (dot == std::string_view::npos) {
        return std::string();
    }
    std::string ext(name.substr(dot + 1));
    for (char &c : ext) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    if (ext != "epub" && ext != "txt") {
        return std::string();
    }
    const std::string_view raw = name.substr(0, dot);
    std::string stem;
    for (size_t i = 0; i < raw.size();) {
        const size_t n = utf8_length(raw, i);
        const auto c = static_cast<uint8_t>(raw[i]);
        if (n == 0 || c < 0x20 || c == 0x7F || std::strchr("\"*/:<>?\\|", static_cast<char>(c)) != nullptr) {
            stem += '_';
            i += n == 0 ? 1 : n;
            continue;
        }
        if (stem.size() + n > kMaxUploadStem) {
            break;  // whole characters only
        }
        stem.append(raw.substr(i, n));
        i += n;
    }
    if (stem.size() > kMaxUploadStem) {
        stem.resize(kMaxUploadStem);  // only "_"s can push past it
    }
    trim_dots_and_spaces(stem);
    if (stem.empty()) {
        stem = "book";
    }
    return stem + "." + ext;
}

int chapter_at(const std::vector<Chapter> &chapters, uint32_t offset)
{
    int found = -1;
    for (size_t i = 0; i < chapters.size(); ++i) {
        if (chapters[i].offset <= offset) {
            found = static_cast<int>(i);
        } else {
            break;  // sorted by offset
        }
    }
    return found;
}

OpenBook::OpenBook(Source &text, BookMeta meta, const PageSpec &spec)
    : window_(text, kWindowBytes), meta_(std::move(meta)), layout_(std::make_unique<Layout>(spec))
{
}

void OpenBook::set_spec(const PageSpec &spec)
{
    layout_ = std::make_unique<Layout>(spec);
    pages_.clear();
    page_ = 0;
    laid_out_page_ = -1;
}

void OpenBook::set_pages(std::vector<Cursor> pages)
{
    pages_ = std::move(pages);
    if (pages_.empty()) {
        pages_.push_back({0, 0});
    }
    laid_out_page_ = -1;
    // Back to the place the reader chose, not where the last layout's page
    // began, so changing sizes back and forth doesn't creep backwards.
    page_ = static_cast<int>(page_of(pages_, anchor_));
}

void OpenBook::go_to_page(int page)
{
    page_ = std::clamp(page, 0, std::max(0, page_count() - 1));
    anchor_ = offset();
}

void OpenBook::go_to_offset(uint32_t offset)
{
    anchor_ = offset;
    page_ = pages_.empty() ? 0 : static_cast<int>(page_of(pages_, offset));
}

uint32_t OpenBook::offset() const
{
    return pages_.empty() ? 0 : pages_[static_cast<size_t>(page_)].offset;
}

int OpenBook::chapter() const
{
    return chapter_at(meta_.chapters, offset());
}

const Page &OpenBook::current()
{
    if (laid_out_page_ != page_) {
        const Cursor start = pages_.empty() ? Cursor{} : pages_[static_cast<size_t>(page_)];
        layout_->page(window_, start, &laid_out_);
        laid_out_page_ = page_;
    }
    return laid_out_;
}

}  // namespace pip::books
