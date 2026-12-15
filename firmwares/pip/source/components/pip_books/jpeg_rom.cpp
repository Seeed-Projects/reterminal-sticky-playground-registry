// The device's JPEG decoder: the ESP32-S3 ROM's TJpgDec (ChaN), so no JPEG
// code is linked in. The host uses libjpeg (jpeg_libjpeg.cpp) behind the same
// interface.
#include <algorithm>
#include <cstring>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pip/books/jpeg.h"
#include "rom/tjpgd.h"

namespace pip::books {
namespace {

constexpr size_t kPoolBytes = 4096;  // TJpgDec's tables and work area (it needs about 3,100)
// A big cover takes seconds. Now and then the decoder lets the idle task run,
// or the task watchdog (5 s) complains.
constexpr int64_t kPauseEveryUs = 1'000'000;

struct Session {
    const uint8_t *data;
    size_t size;
    size_t at;
    gfx::GrayImage *out;
    int right;   // the widest and tallest decoded so far
    int bottom;
    int64_t pause_at;  // esp_timer time of the next pause
};

UINT read_input(JDEC *decoder, BYTE *into, UINT wanted)
{
    auto *session = static_cast<Session *>(decoder->device);
    const size_t count = std::min<size_t>(wanted, session->size - session->at);
    if (into != nullptr) {
        std::memcpy(into, session->data + session->at, count);
    }
    session->at += count;
    return static_cast<UINT>(count);
}

// A block of RGB888 pixels, written as grays.
UINT write_output(JDEC *decoder, void *bitmap, JRECT *rect)
{
    auto *session = static_cast<Session *>(decoder->device);
    gfx::GrayImage &out = *session->out;
    const auto *rgb = static_cast<const uint8_t *>(bitmap);
    const int width = rect->right - rect->left + 1;
    for (int y = rect->top; y <= rect->bottom; ++y) {
        const uint8_t *from = rgb + static_cast<size_t>(y - rect->top) * width * 3;
        if (y >= out.height) {
            break;
        }
        uint8_t *to = out.pixels.data() + static_cast<size_t>(y) * out.width;
        for (int x = rect->left; x <= rect->right && x < out.width; ++x, from += 3) {
            to[x] = static_cast<uint8_t>((77 * from[0] + 150 * from[1] + 29 * from[2]) >> 8);
        }
    }
    session->right = std::max(session->right, static_cast<int>(rect->right) + 1);
    session->bottom = std::max(session->bottom, static_cast<int>(rect->bottom) + 1);
    if (esp_timer_get_time() >= session->pause_at) {
        vTaskDelay(1);
        session->pause_at = esp_timer_get_time() + kPauseEveryUs;
    }
    return 1;
}

JpegResult from_tjpgd(JRESULT result)
{
    switch (result) {
    case JDR_OK:
        return JpegResult::Ok;
    case JDR_MEM1:
    case JDR_MEM2:
        return JpegResult::NoMemory;
    case JDR_FMT2:
    case JDR_FMT3:
        return JpegResult::Unsupported;
    default:
        return JpegResult::Damaged;
    }
}

}  // namespace

bool jpeg_decoder_present()
{
    return true;
}

JpegResult decode_jpeg_scaled(const uint8_t *data, size_t size, int scale, gfx::GrayImage &out)
{
    out = gfx::GrayImage{};
    void *pool = heap_caps_malloc(kPoolBytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (pool == nullptr) {
        return JpegResult::NoMemory;
    }
    Session session{data, size, 0, &out, 0, 0, esp_timer_get_time() + kPauseEveryUs};
    JDEC decoder;
    JRESULT result = jd_prepare(&decoder, read_input, pool, kPoolBytes, &session);
    if (result == JDR_OK) {
        // Room for a partial block's pixel at the right and bottom edges.
        out.width = static_cast<int>(decoder.width >> scale) + 1;
        out.height = static_cast<int>(decoder.height >> scale) + 1;
        // Without C++ exceptions a failed allocation aborts: look first.
        const size_t bytes = static_cast<size_t>(out.width) * out.height;
        if (heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) < bytes + 64 * 1024) {
            result = JDR_MEM1;
        } else {
            out.pixels.assign(bytes, 0xFF);
            result = jd_decomp(&decoder, write_output, static_cast<BYTE>(scale));
        }
    }
    heap_caps_free(pool);
    if (result != JDR_OK) {
        out = gfx::GrayImage{};
        return from_tjpgd(result);
    }
    // Trim to what was decoded.
    const int width = std::clamp(session.right, 1, out.width);
    const int height = std::clamp(session.bottom, 1, out.height);
    if (width != out.width) {
        for (int y = 1; y < height; ++y) {
            std::memmove(out.pixels.data() + static_cast<size_t>(y) * width,
                         out.pixels.data() + static_cast<size_t>(y) * out.width, width);
        }
    }
    out.width = width;
    out.height = height;
    out.pixels.resize(static_cast<size_t>(width) * height);
    return JpegResult::Ok;
}

}  // namespace pip::books
