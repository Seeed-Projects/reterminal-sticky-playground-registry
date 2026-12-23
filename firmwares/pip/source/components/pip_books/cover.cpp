#include "pip/books/cover.h"

#include <cstring>

#include "pip/books/epub.h"
#include "pip/books/jpeg.h"
#include "pip/books/zip.h"

namespace pip::books {
namespace {

bool ends_with_ignoring_case(std::string_view text, std::string_view end)
{
    if (text.size() < end.size()) {
        return false;
    }
    for (size_t i = 0; i < end.size(); ++i) {
        char c = text[text.size() - end.size() + i];
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        if (c != end[i]) {
            return false;
        }
    }
    return true;
}

bool contains_ignoring_case(std::string_view text, std::string_view word)
{
    for (size_t at = 0; at + word.size() <= text.size(); ++at) {
        bool same = true;
        for (size_t i = 0; i < word.size() && same; ++i) {
            char c = text[at + i];
            if (c >= 'A' && c <= 'Z') {
                c = static_cast<char>(c - 'A' + 'a');
            }
            same = c == word[i];
        }
        if (same) {
            return true;
        }
    }
    return false;
}

bool is_jpeg_name(std::string_view name)
{
    return ends_with_ignoring_case(name, ".jpg") || ends_with_ignoring_case(name, ".jpeg");
}

CoverResult from_zip(Zip::Error error)
{
    switch (error) {
    case Zip::Error::None:
        return CoverResult::Ok;
    case Zip::Error::TooBig:
        return CoverResult::TooBig;
    case Zip::Error::ReadError:
        return CoverResult::ReadError;
    case Zip::Error::NoMemory:
        return CoverResult::NoMemory;
    default:
        return CoverResult::Damaged;
    }
}

CoverResult from_jpeg(JpegResult result)
{
    switch (result) {
    case JpegResult::Ok:
        return CoverResult::Ok;
    case JpegResult::Unsupported:
        return CoverResult::Unsupported;
    case JpegResult::TooBig:
        return CoverResult::TooBig;
    case JpegResult::NoMemory:
        return CoverResult::NoMemory;
    default:
        return CoverResult::Damaged;
    }
}

int get_u16(const uint8_t *at)
{
    return (at[0] << 8) | at[1];
}

}  // namespace

const char *jpeg_result_name(JpegResult result)
{
    switch (result) {
    case JpegResult::Ok:
        return "ok";
    case JpegResult::NotJpeg:
        return "not a JPEG";
    case JpegResult::Unsupported:
        return "a kind of JPEG the decoder doesn't take";
    case JpegResult::Damaged:
        return "damaged";
    case JpegResult::TooBig:
        return "too big";
    case JpegResult::NoMemory:
        return "no memory";
    }
    return "?";
}

const char *cover_result_name(CoverResult result)
{
    switch (result) {
    case CoverResult::Ok:
        return "ok";
    case CoverResult::NoCover:
        return "no cover";
    case CoverResult::Unsupported:
        return "a picture Pip can't decode";
    case CoverResult::Damaged:
        return "damaged";
    case CoverResult::TooBig:
        return "too big";
    case CoverResult::NoMemory:
        return "no memory";
    case CoverResult::ReadError:
        return "read error";
    }
    return "?";
}

bool read_jpeg_header(const uint8_t *data, size_t size, JpegHeader &header)
{
    header = JpegHeader{};
    if (data == nullptr || size < 4 || data[0] != 0xFF || data[1] != 0xD8) {
        return false;
    }
    size_t at = 2;
    while (at + 4 <= size) {
        if (data[at] != 0xFF) {
            return false;
        }
        const uint8_t marker = data[at + 1];
        if (marker == 0xFF) {  // fill byte
            ++at;
            continue;
        }
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) {  // no length
            at += 2;
            continue;
        }
        if (marker == 0xD9 || marker == 0xDA) {
            return false;  // the end, or the picture data, before any frame header
        }
        const size_t length = static_cast<size_t>(get_u16(data + at + 2));
        if (length < 2 || at + 2 + length > size) {
            return false;
        }
        const bool frame = marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
        if (!frame) {
            at += 2 + length;
            continue;
        }
        const uint8_t *segment = data + at + 4;
        if (length < 8) {
            return false;
        }
        const int precision = segment[0];
        header.height = get_u16(segment + 1);
        header.width = get_u16(segment + 3);
        const int components = segment[5];
        if (header.width <= 0 || header.height <= 0 || length < 8 + 3 * static_cast<size_t>(components)) {
            return false;
        }
        // What the ROM's TJpgDec takes: baseline (SOF0), 8-bit, Y Cb Cr with
        // the color at full size beside 1×1, 2×1 or 2×2 luma.
        bool supported = marker == 0xC0 && precision == 8 && components == 3;
        for (int i = 0; supported && i < components; ++i) {
            const uint8_t sampling = segment[6 + 3 * i + 1];
            supported = i == 0 ? (sampling == 0x11 || sampling == 0x21 || sampling == 0x22) : sampling == 0x11;
        }
        header.supported = supported;
        return true;
    }
    return false;
}

JpegResult decode_jpeg(const uint8_t *data, size_t size, int min_w, int min_h, gfx::GrayImage &out)
{
    out = gfx::GrayImage{};
    JpegHeader header;
    if (!read_jpeg_header(data, size, header)) {
        return size >= 2 && data[0] == 0xFF && data[1] == 0xD8 ? JpegResult::Damaged : JpegResult::NotJpeg;
    }
    if (!header.supported || !jpeg_decoder_present()) {
        return JpegResult::Unsupported;
    }
    int scale = 0;
    for (int s = 3; s > 0; --s) {
        if ((header.width >> s) >= min_w && (header.height >> s) >= min_h) {
            scale = s;
            break;
        }
    }
    const size_t pixels = static_cast<size_t>((header.width >> scale) + 1) * ((header.height >> scale) + 1);
    if (pixels > kMaxJpegPixels) {
        return JpegResult::TooBig;
    }
    return decode_jpeg_scaled(data, size, scale, out);
}

CoverResult read_cover(Source &epub, Inflater &inflater, std::string &image)
{
    image.clear();
    if (!inflater.ready()) {
        return CoverResult::NoMemory;
    }
    Zip zip;
    const Zip::Error opened = zip.open(epub);
    if (opened != Zip::Error::None) {
        return from_zip(opened);
    }
    EpubInfo info;
    read_epub(zip, inflater, info, false);  // a book that can't be read may still have its cover
    const ZipEntry *entry = info.cover.empty() ? nullptr : zip.find(info.cover);
    if (entry == nullptr) {
        // No cover named: a JPEG named like one, else a PNG (which says why
        // there's no cover yet).
        for (const ZipEntry &candidate : zip.entries()) {
            const std::string_view name = candidate.name;
            if (contains_ignoring_case(name, "cover") &&
                (is_jpeg_name(name) || (entry == nullptr && ends_with_ignoring_case(name, ".png")))) {
                entry = &candidate;
                if (is_jpeg_name(name)) {
                    break;
                }
            }
        }
    }
    if (entry == nullptr) {
        return CoverResult::NoCover;
    }
    return from_zip(zip.read(entry->name, inflater, image, kMaxCoverBytes));
}

CoverResult decode_cover(const std::string &image, int box_w, int box_h, gfx::GrayImage &out)
{
    out = gfx::GrayImage{};
    const auto *data = reinterpret_cast<const uint8_t *>(image.data());
    JpegHeader header;
    if (!read_jpeg_header(data, image.size(), header)) {
        return image.size() >= 2 && data[0] == 0xFF && data[1] == 0xD8 ? CoverResult::Damaged
                                                                        : CoverResult::Unsupported;
    }
    const gfx::Size fit = gfx::fit_size(header.width, header.height, box_w, box_h);
    gfx::GrayImage decoded;
    const JpegResult result = decode_jpeg(data, image.size(), fit.w, fit.h, decoded);
    if (result != JpegResult::Ok) {
        return from_jpeg(result);
    }
    if (decoded.width == fit.w && decoded.height == fit.h) {
        out = std::move(decoded);
    } else {
        out = gfx::resample(gfx::view_of(decoded), fit.w, fit.h);
    }
    return out.empty() ? CoverResult::NoMemory : CoverResult::Ok;
}

}  // namespace pip::books
