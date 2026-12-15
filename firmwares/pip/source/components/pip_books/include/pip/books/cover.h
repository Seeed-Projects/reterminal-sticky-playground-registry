#pragma once

#include <cstdint>
#include <string>

#include "pip/books/inflate.h"
#include "pip/books/io.h"
#include "pip/gfx/gray_image.h"

// Book covers (plan §4.4): found in the EPUB, decoded on Pip and kept in the
// book's cache folder in 256 grays: a thumbnail for the library and, when the
// sleep screen shows the book, a whole-screen one.
namespace pip::books {

enum class CoverResult : uint8_t { Ok, NoCover, Unsupported, Damaged, TooBig, NoMemory, ReadError };

const char *cover_result_name(CoverResult result);

inline constexpr uint32_t kMaxCoverBytes = 8 * 1024 * 1024;

// The cover picture's file, read whole: the package's own (EPUB 3
// cover-image, else EPUB 2's <meta name="cover">), else a JPEG or PNG in the
// book named like a cover. NoCover when there's none.
CoverResult read_cover(Source &epub, Inflater &inflater, std::string &image);

// The picture fitted inside box_w × box_h, in grays. JPEG only for now: PNG
// and the rest are Unsupported.
CoverResult decode_cover(const std::string &image, int box_w, int box_h, gfx::GrayImage &out);

}  // namespace pip::books
