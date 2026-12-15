#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

// Bytes in and out for the book code: files on the card on the device,
// memory in host tests.
namespace pip::books {

// Random-access bytes.
class Source {
public:
    virtual ~Source() = default;
    virtual uint32_t size() const = 0;
    // Reads up to len bytes at offset. Returns how many were read: fewer at
    // the end, 0 past it or on an error.
    virtual size_t read(uint32_t offset, void *out, size_t len) = 0;
};

// Where output goes. A write that returns false stops the work.
class Sink {
public:
    virtual ~Sink() = default;
    virtual bool write(const void *data, size_t len) = 0;
};

class MemorySource : public Source {
public:
    explicit MemorySource(std::string_view bytes) : bytes_(bytes) {}
    uint32_t size() const override { return static_cast<uint32_t>(bytes_.size()); }
    size_t read(uint32_t offset, void *out, size_t len) override;

private:
    std::string_view bytes_;
};

class StringSink : public Sink {
public:
    bool write(const void *data, size_t len) override
    {
        bytes.append(static_cast<const char *>(data), len);
        return true;
    }
    std::string bytes;
};

// A file read through `bounce`, a buffer the caller owns, which also keeps
// the last block read for small reads nearby. On the device it is internal
// DMA-capable RAM, and the file is read only in whole 512-byte sectors from
// sector boundaries into it: ESP-IDF's card driver reads any other
// destination (PSRAM, or not 4-byte aligned) one sector per command through
// a copy. (PSRAM buffers made SD writes 3.4x slower in spike F1.)
// Reads go through the file descriptor (POSIX read()), never fread(): on
// the device fread() on an unbuffered FILE fetches one byte per call, about
// 27 KB/s, which made Moby Dick take 46 s to lay out.
class FileSource : public Source {
public:
    static constexpr uint32_t kSector = 512;

    FileSource(FILE *file, uint8_t *bounce, size_t bounce_size);
    uint32_t size() const override { return size_; }
    size_t read(uint32_t offset, void *out, size_t len) override;
    uint32_t file_reads() const { return file_reads_; }  // freads, for timing logs

private:
    FILE *file_;
    int fd_ = -1;
    uint8_t *bounce_;
    size_t block_;     // bytes read at a time: the bounce, in whole sectors
    uint32_t align_;   // kSector, or 1 for a bounce smaller than a sector
    uint32_t size_ = 0;
    long position_ = -1;  // where the file is, to skip needless seeks
    uint32_t base_ = 0;   // the file offset the bounce holds...
    size_t held_ = 0;     // ...and how many bytes of it
    uint32_t file_reads_ = 0;
};

// Writes a file in buffer-sized pieces, through a buffer the caller owns (see
// FileSource). flush() writes what is left.
class FileSink : public Sink {
public:
    FileSink(FILE *file, uint8_t *buffer, size_t capacity) : file_(file), buffer_(buffer), capacity_(capacity) {}
    bool write(const void *data, size_t len) override;
    bool flush();
    uint32_t written() const { return written_; }

private:
    FILE *file_;
    uint8_t *buffer_;
    size_t capacity_;
    size_t used_ = 0;
    uint32_t written_ = 0;
    bool failed_ = false;
};

// Passes bytes on, counting them; refuses anything past `limit`.
class CountingSink : public Sink {
public:
    CountingSink(Sink &next, uint32_t limit) : next_(next), limit_(limit) {}
    bool write(const void *data, size_t len) override;
    uint32_t count() const { return count_; }
    bool over_limit() const { return over_; }
    uint32_t crc() const { return crc_; }

private:
    Sink &next_;
    uint32_t limit_;
    uint32_t count_ = 0;
    uint32_t crc_ = 0;
    bool over_ = false;
};

// CRC-32 (the zip and PNG one), continued from `crc` (0 to start).
uint32_t crc32(uint32_t crc, const void *data, size_t len);

}  // namespace pip::books
