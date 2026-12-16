#include "pip/books/zip.h"

#include <algorithm>
#include <cstring>

namespace pip::books {
namespace {

constexpr uint32_t kEndSignature = 0x06054b50;
constexpr uint32_t kCentralSignature = 0x02014b50;
constexpr uint32_t kLocalSignature = 0x04034b50;
constexpr size_t kEndSize = 22;
constexpr size_t kCentralSize = 46;
constexpr size_t kLocalSize = 30;
constexpr size_t kMaxComment = 0xFFFF;

uint16_t u16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

uint32_t u32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

bool equal_ignoring_case(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        char x = a[i];
        char y = b[i];
        if (x >= 'A' && x <= 'Z') {
            x = static_cast<char>(x - 'A' + 'a');
        }
        if (y >= 'A' && y <= 'Z') {
            y = static_cast<char>(y - 'A' + 'a');
        }
        if (x != y) {
            return false;
        }
    }
    return true;
}

}  // namespace

const char *zip_error_name(Zip::Error error)
{
    switch (error) {
    case Zip::Error::None:
        return "ok";
    case Zip::Error::NotZip:
        return "not a zip";
    case Zip::Error::Damaged:
        return "damaged";
    case Zip::Error::Unsupported:
        return "unsupported";
    case Zip::Error::TooBig:
        return "too big";
    case Zip::Error::ReadError:
        return "read error";
    case Zip::Error::Stopped:
        return "stopped";
    case Zip::Error::NoMemory:
        return "no memory";
    }
    return "?";
}

Zip::Error Zip::open(Source &source)
{
    source_ = &source;
    entries_.clear();
    const uint32_t size = source.size();
    if (size < kEndSize) {
        return Error::NotZip;
    }
    // The end record sits in the last 22 bytes, or before a comment of up to 64 KB.
    const uint32_t tail = static_cast<uint32_t>(std::min<size_t>(size, kEndSize + kMaxComment));
    std::vector<uint8_t> buffer(tail);
    if (source.read(size - tail, buffer.data(), tail) != tail) {
        return Error::ReadError;
    }
    const uint8_t *end = nullptr;
    for (size_t i = tail - kEndSize + 1; i-- > 0;) {
        if (u32(&buffer[i]) == kEndSignature) {
            end = &buffer[i];
            break;
        }
    }
    if (end == nullptr) {
        return Error::NotZip;
    }
    const uint16_t count = u16(end + 10);
    const uint32_t directory_size = u32(end + 12);
    const uint32_t directory_offset = u32(end + 16);
    if (count == 0xFFFF || directory_offset == 0xFFFFFFFF) {
        return Error::Unsupported;  // zip64
    }
    if (static_cast<uint64_t>(directory_offset) + directory_size > size || count > kMaxEntries) {
        return Error::Damaged;
    }
    buffer.resize(directory_size);
    if (source.read(directory_offset, buffer.data(), directory_size) != directory_size) {
        return Error::ReadError;
    }
    entries_.reserve(count);
    size_t at = 0;
    for (uint16_t i = 0; i < count; ++i) {
        if (at + kCentralSize > buffer.size() || u32(&buffer[at]) != kCentralSignature) {
            entries_.clear();
            return Error::Damaged;
        }
        const uint8_t *h = &buffer[at];
        const uint16_t name_length = u16(h + 28);
        const size_t record = kCentralSize + name_length + u16(h + 30) + u16(h + 32);
        if (at + record > buffer.size()) {
            entries_.clear();
            return Error::Damaged;
        }
        ZipEntry entry;
        entry.flags = u16(h + 8);
        entry.method = u16(h + 10);
        entry.crc = u32(h + 16);
        entry.compressed = u32(h + 20);
        entry.size = u32(h + 24);
        entry.header_offset = u32(h + 42);
        entry.name.assign(reinterpret_cast<const char *>(h + kCentralSize), name_length);
        entries_.push_back(std::move(entry));
        at += record;
    }
    return Error::None;
}

const ZipEntry *Zip::find(std::string_view name) const
{
    for (const ZipEntry &entry : entries_) {
        if (entry.name == name) {
            return &entry;
        }
    }
    for (const ZipEntry &entry : entries_) {
        if (equal_ignoring_case(entry.name, name)) {
            return &entry;
        }
    }
    return nullptr;
}

Zip::Error Zip::extract(const ZipEntry &entry, Inflater &inflater, Sink &out, uint32_t limit) const
{
    if (source_ == nullptr) {
        return Error::NotZip;
    }
    if ((entry.flags & 0x1) != 0 || entry.compressed == 0xFFFFFFFF || entry.size == 0xFFFFFFFF) {
        return Error::Unsupported;  // encrypted, or zip64
    }
    if (entry.method != 0 && entry.method != 8) {
        return Error::Unsupported;
    }
    if (entry.size > limit) {
        return Error::TooBig;
    }
    uint8_t local[kLocalSize];
    if (source_->read(entry.header_offset, local, kLocalSize) != kLocalSize) {
        return Error::ReadError;
    }
    if (u32(local) != kLocalSignature) {
        return Error::Damaged;
    }
    const uint64_t data = static_cast<uint64_t>(entry.header_offset) + kLocalSize + u16(local + 26) + u16(local + 28);
    if (data + entry.compressed > source_->size()) {
        return Error::Damaged;
    }
    CountingSink counted(out, std::min(limit, entry.size));
    if (entry.method == 0) {
        if (entry.compressed != entry.size) {
            return Error::Damaged;
        }
        uint8_t chunk[1024];
        uint32_t done = 0;
        while (done < entry.size) {
            const size_t want = std::min<size_t>(sizeof(chunk), entry.size - done);
            if (source_->read(static_cast<uint32_t>(data) + done, chunk, want) != want) {
                return Error::ReadError;
            }
            if (!counted.write(chunk, want)) {
                return counted.over_limit() ? Error::Damaged : Error::Stopped;
            }
            done += static_cast<uint32_t>(want);
        }
    } else {
        switch (inflater.run(*source_, static_cast<uint32_t>(data), entry.compressed, counted)) {
        case Inflater::Result::Ok:
            break;
        case Inflater::Result::Corrupt:
            return Error::Damaged;
        case Inflater::Result::ReadError:
            return Error::ReadError;
        case Inflater::Result::NoMemory:
            return Error::NoMemory;
        case Inflater::Result::Stopped:
            // More than the directory said is damage; anything else is the caller's sink.
            return counted.over_limit() ? Error::Damaged : Error::Stopped;
        }
    }
    if (counted.count() != entry.size || counted.crc() != entry.crc) {
        return Error::Damaged;
    }
    return Error::None;
}

Zip::Error Zip::read(std::string_view name, Inflater &inflater, std::string &out, uint32_t limit) const
{
    out.clear();
    const ZipEntry *entry = find(name);
    if (entry == nullptr) {
        return Error::Damaged;
    }
    if (entry->size > limit) {
        return Error::TooBig;
    }
    StringSink sink;
    sink.bytes.reserve(entry->size);
    const Error error = extract(*entry, inflater, sink, limit);
    if (error == Error::None) {
        out = std::move(sink.bytes);
    }
    return error;
}

}  // namespace pip::books
