#pragma once

#include <cstdint>

#include "pip/books/io.h"

namespace pip::books {

// Inflates raw DEFLATE data (a zip entry) piece by piece into a Sink. On the
// device it is the ESP32-S3 ROM's tinfl (inflate_rom.cpp); on the host, zlib
// (inflate_zlib.cpp). Its buffers (about 45 KB) are allocated once, up front.
class Inflater {
public:
    enum class Result : uint8_t { Ok, Corrupt, ReadError, Stopped, NoMemory };

    Inflater();
    ~Inflater();
    Inflater(const Inflater &) = delete;
    Inflater &operator=(const Inflater &) = delete;

    bool ready() const { return state_ != nullptr; }

    // Inflates the `compressed` bytes at `offset` in `in` into `out`. Stopped
    // means `out` refused a write.
    Result run(Source &in, uint32_t offset, uint32_t compressed, Sink &out);

private:
    struct State;
    State *state_ = nullptr;
};

}  // namespace pip::books
