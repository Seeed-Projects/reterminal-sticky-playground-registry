// The device's Inflater: the ESP32-S3 ROM's tinfl, so no inflate code is
// linked in. The host uses zlib (inflate_zlib.cpp) behind the same interface.
#include <algorithm>
#include <cstdlib>

#include "esp_heap_caps.h"
#include "miniz.h"
#include "pip/books/inflate.h"

namespace pip::books {

namespace {
constexpr size_t kInSize = 4096;
}  // namespace

struct Inflater::State {
    tinfl_decompressor decompressor;
    uint8_t *window;  // TINFL_LZ_DICT_SIZE, the output wraps around it
    uint8_t *in;      // internal DMA-capable RAM, read straight from the card
};

Inflater::Inflater()
{
    auto *state = static_cast<State *>(heap_caps_malloc(sizeof(State), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (state == nullptr) {
        return;
    }
    state->window = static_cast<uint8_t *>(heap_caps_malloc(TINFL_LZ_DICT_SIZE, MALLOC_CAP_SPIRAM));
    state->in = static_cast<uint8_t *>(heap_caps_malloc(kInSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    if (state->window == nullptr || state->in == nullptr) {
        heap_caps_free(state->window);
        heap_caps_free(state->in);
        heap_caps_free(state);
        return;
    }
    state_ = state;
}

Inflater::~Inflater()
{
    if (state_ != nullptr) {
        heap_caps_free(state_->window);
        heap_caps_free(state_->in);
        heap_caps_free(state_);
    }
}

Inflater::Result Inflater::run(Source &in, uint32_t offset, uint32_t compressed, Sink &out)
{
    if (state_ == nullptr) {
        return Result::NoMemory;
    }
    tinfl_decompressor *d = &state_->decompressor;
    tinfl_init(d);
    uint32_t read = 0;
    size_t in_at = 0;
    size_t in_left = 0;
    size_t window_at = 0;
    while (true) {
        if (in_left == 0 && read < compressed) {
            const size_t want = std::min<size_t>(kInSize, compressed - read);
            const size_t got = in.read(offset + read, state_->in, want);
            if (got != want) {
                return Result::ReadError;
            }
            read += static_cast<uint32_t>(got);
            in_at = 0;
            in_left = got;
        }
        size_t in_bytes = in_left;
        size_t out_bytes = TINFL_LZ_DICT_SIZE - window_at;
        const mz_uint32 flags = read < compressed ? TINFL_FLAG_HAS_MORE_INPUT : 0;
        const tinfl_status status = tinfl_decompress(d, state_->in + in_at, &in_bytes, state_->window,
                                                     state_->window + window_at, &out_bytes, flags);
        in_at += in_bytes;
        in_left -= in_bytes;
        if (out_bytes > 0 && !out.write(state_->window + window_at, out_bytes)) {
            return Result::Stopped;
        }
        window_at = (window_at + out_bytes) & (TINFL_LZ_DICT_SIZE - 1);
        if (status == TINFL_STATUS_DONE) {
            return Result::Ok;
        }
        if (status < TINFL_STATUS_DONE) {
            return Result::Corrupt;
        }
        if (status == TINFL_STATUS_NEEDS_MORE_INPUT && in_left == 0 && read >= compressed) {
            return Result::Corrupt;  // the data ended early
        }
    }
}

}  // namespace pip::books
