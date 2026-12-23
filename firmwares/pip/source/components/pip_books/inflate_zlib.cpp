// The host's Inflater: zlib's raw inflate. The device uses the ROM's tinfl
// (inflate_rom.cpp) behind the same interface.
#include <zlib.h>

#include <algorithm>
#include <new>

#include "pip/books/inflate.h"

namespace pip::books {

namespace {
constexpr size_t kInSize = 4096;
constexpr size_t kOutSize = 16384;
}  // namespace

struct Inflater::State {
    z_stream stream{};
    unsigned char in[kInSize];
    unsigned char out[kOutSize];
};

Inflater::Inflater() : state_(new (std::nothrow) State) {}

Inflater::~Inflater()
{
    delete state_;
}

Inflater::Result Inflater::run(Source &in, uint32_t offset, uint32_t compressed, Sink &out)
{
    if (state_ == nullptr) {
        return Result::NoMemory;
    }
    z_stream &z = state_->stream;
    z = z_stream{};
    if (inflateInit2(&z, -MAX_WBITS) != Z_OK) {
        return Result::NoMemory;
    }
    uint32_t read = 0;
    Result result = Result::Corrupt;
    while (true) {
        if (z.avail_in == 0 && read < compressed) {
            const size_t want = std::min<size_t>(kInSize, compressed - read);
            const size_t got = in.read(offset + read, state_->in, want);
            if (got != want) {
                result = Result::ReadError;
                break;
            }
            read += static_cast<uint32_t>(got);
            z.next_in = state_->in;
            z.avail_in = static_cast<uInt>(got);
        }
        z.next_out = state_->out;
        z.avail_out = kOutSize;
        const int status = inflate(&z, Z_NO_FLUSH);
        const size_t produced = kOutSize - z.avail_out;
        if (produced > 0 && !out.write(state_->out, produced)) {
            result = Result::Stopped;
            break;
        }
        if (status == Z_STREAM_END) {
            result = Result::Ok;
            break;
        }
        if (status != Z_OK && status != Z_BUF_ERROR) {
            break;  // corrupt
        }
        if (status == Z_BUF_ERROR && z.avail_in == 0 && read >= compressed) {
            break;  // the data ended early
        }
    }
    inflateEnd(&z);
    return result;
}

}  // namespace pip::books
