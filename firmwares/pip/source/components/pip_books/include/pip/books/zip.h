#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "pip/books/inflate.h"
#include "pip/books/io.h"

namespace pip::books {

struct ZipEntry {
    std::string name;
    uint32_t header_offset = 0;  // the local file header
    uint32_t compressed = 0;
    uint32_t size = 0;
    uint32_t crc = 0;
    uint16_t method = 0;  // 0 stored, 8 deflated
    uint16_t flags = 0;
};

// A zip archive's central directory, and its entries read on request.
// Stored and deflated entries only; no zip64 and no encryption.
class Zip {
public:
    enum class Error : uint8_t { None, NotZip, Damaged, Unsupported, TooBig, ReadError, Stopped, NoMemory };

    static constexpr size_t kMaxEntries = 4096;

    Error open(Source &source);
    const std::vector<ZipEntry> &entries() const { return entries_; }
    // By exact name, else ignoring ASCII case.
    const ZipEntry *find(std::string_view name) const;

    // Streams an entry into `out`, checking its length and CRC. More than
    // `limit` bytes is TooBig.
    Error extract(const ZipEntry &entry, Inflater &inflater, Sink &out, uint32_t limit) const;
    // A whole (small) entry into memory.
    Error read(std::string_view name, Inflater &inflater, std::string &out, uint32_t limit) const;

private:
    Source *source_ = nullptr;
    std::vector<ZipEntry> entries_;
};

const char *zip_error_name(Zip::Error error);

}  // namespace pip::books
