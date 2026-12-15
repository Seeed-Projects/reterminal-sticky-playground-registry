#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "pip/books/inflate.h"
#include "pip/books/zip.h"

namespace pip::books {

struct TocEntry {
    std::string label;
    std::string path;      // the document, a path inside the zip
    std::string fragment;  // the id inside it; empty for its start
    uint8_t depth = 0;     // 0 for the top level
};

struct EpubInfo {
    std::string title;
    std::string author;
    std::string language;
    std::string cover;               // the cover image's path, if the book names one
    std::vector<std::string> spine;  // documents in reading order (paths inside the zip)
    std::vector<TocEntry> toc;       // the EPUB 3 nav document's, else the NCX's
};

enum class EpubError : uint8_t { None, NotZip, Damaged, NoPackage, NoText, Locked, TooBig, NoMemory, ReadError };

const char *epub_error_name(EpubError error);

// Reads container.xml, the package (metadata, manifest, spine) and, when
// `with_toc`, the table of contents. Locked: the text is encrypted (DRM).
EpubError read_epub(const Zip &zip, Inflater &inflater, EpubInfo &info, bool with_toc = true);

// A link's target inside the zip, from the directory of the document it is
// in: percent-decoded, "./" and "../" resolved, the "#fragment" split off.
std::string resolve_href(std::string_view base_dir, std::string_view href, std::string *fragment = nullptr);

// The directory part of a zip path, with its trailing slash ("" at the top).
std::string_view directory_of(std::string_view path);

// Collapses whitespace runs to single spaces and trims the ends.
std::string tidy_label(std::string_view text);

}  // namespace pip::books
