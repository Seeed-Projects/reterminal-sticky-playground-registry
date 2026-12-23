#include "pip/books/io.h"

#include <unistd.h>

#include <algorithm>
#include <array>
#include <cstring>

namespace pip::books {
namespace {

constexpr std::array<uint32_t, 256> make_crc_table()
{
    std::array<uint32_t, 256> table{};
    for (uint32_t i = 0; i < 256; ++i) {
        uint32_t c = i;
        for (int bit = 0; bit < 8; ++bit) {
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        }
        table[i] = c;
    }
    return table;
}

constexpr std::array<uint32_t, 256> kCrcTable = make_crc_table();

}  // namespace

uint32_t crc32(uint32_t crc, const void *data, size_t len)
{
    const auto *bytes = static_cast<const uint8_t *>(data);
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc = kCrcTable[(crc ^ bytes[i]) & 0xFF] ^ (crc >> 8);
    }
    return ~crc;
}

size_t MemorySource::read(uint32_t offset, void *out, size_t len)
{
    if (offset >= bytes_.size()) {
        return 0;
    }
    const size_t n = std::min<size_t>(len, bytes_.size() - offset);
    std::memcpy(out, bytes_.data() + offset, n);
    return n;
}

FileSource::FileSource(FILE *file, uint8_t *bounce, size_t bounce_size)
    : file_(file),
      bounce_(bounce),
      block_(bounce_size >= kSector ? bounce_size / kSector * kSector : bounce_size),
      align_(bounce_size >= kSector ? kSector : 1)
{
    if (file_ != nullptr) {
        std::fflush(file_);  // anything written through the FILE reaches the file first
        fd_ = fileno(file_);
        const off_t end = fd_ >= 0 ? lseek(fd_, 0, SEEK_END) : -1;
        size_ = end > 0 ? static_cast<uint32_t>(end) : 0;
        position_ = end;
    }
}

size_t FileSource::read(uint32_t offset, void *out, size_t len)
{
    if (fd_ < 0 || offset >= size_ || block_ == 0) {
        return 0;
    }
    len = std::min<size_t>(len, size_ - offset);
    auto *dest = static_cast<uint8_t *>(out);
    size_t done = 0;
    while (done < len) {
        const uint32_t at = offset + static_cast<uint32_t>(done);
        if (at < base_ || at >= base_ + held_) {
            // Load the block holding `at`, from a sector boundary.
            const uint32_t start = at / align_ * align_;
            held_ = 0;
            if (position_ != static_cast<long>(start)) {
                if (lseek(fd_, static_cast<off_t>(start), SEEK_SET) != static_cast<off_t>(start)) {
                    position_ = -1;
                    break;
                }
                position_ = static_cast<long>(start);
            }
            const size_t want = std::min<size_t>(block_, size_ - start);
            size_t got = 0;
            while (got < want) {
                const ssize_t n = ::read(fd_, bounce_ + got, want - got);
                if (n <= 0) {
                    break;
                }
                got += static_cast<size_t>(n);
            }
            ++file_reads_;
            base_ = start;
            held_ = got;
            position_ = got == want ? position_ + static_cast<long>(got) : -1;  // an error or the end: seek next time
            if (at >= base_ + held_) {
                break;
            }
        }
        const size_t n = std::min<size_t>(len - done, base_ + held_ - at);
        std::memcpy(dest + done, bounce_ + (at - base_), n);
        done += n;
    }
    return done;
}

bool FileSink::write(const void *data, size_t len)
{
    const auto *bytes = static_cast<const uint8_t *>(data);
    while (len > 0 && !failed_) {
        const size_t n = std::min(len, capacity_ - used_);
        std::memcpy(buffer_ + used_, bytes, n);
        used_ += n;
        bytes += n;
        len -= n;
        if (used_ == capacity_) {
            flush();
        }
    }
    return !failed_;
}

bool FileSink::flush()
{
    if (used_ > 0 && !failed_) {
        if (std::fwrite(buffer_, 1, used_, file_) != used_) {
            failed_ = true;
        } else {
            written_ += static_cast<uint32_t>(used_);
        }
        used_ = 0;
    }
    return !failed_;
}

bool CountingSink::write(const void *data, size_t len)
{
    if (static_cast<uint64_t>(count_) + len > limit_) {
        over_ = true;
        return false;
    }
    count_ += static_cast<uint32_t>(len);
    crc_ = crc32(crc_, data, len);
    return next_.write(data, len);
}

}  // namespace pip::books
