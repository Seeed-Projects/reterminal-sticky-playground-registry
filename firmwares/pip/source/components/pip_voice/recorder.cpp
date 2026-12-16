#include "pip/voice/recorder.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstring>

#include "bsp_sticky/pins.h"
#include "driver/gpio.h"
#include "driver/i2s_pdm.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pip/voice/voice.h"

namespace pip::voice {
namespace {

constexpr char kTag[] = "voice";
constexpr size_t kChunk = 32 * 1024;
constexpr size_t kRingBytes = 256 * 1024;  // 8 s of audio
constexpr uint32_t kDmaFrames = 512;       // samples per DMA buffer: 32 ms
constexpr uint32_t kDmaBuffers = 8;
constexpr int64_t kSyncEveryUs = 2000000;

i2s_chan_handle_t s_rx = nullptr;
RingbufHandle_t s_ring = nullptr;
uint8_t *s_stage = nullptr;  // internal DMA RAM, kChunk bytes
size_t s_fill = 0;
bool s_first_flush = true;
int s_fd = -1;
uint32_t s_written = 0;  // audio bytes in the file
bool s_write_error = false;

TaskHandle_t s_reader = nullptr;
TaskHandle_t s_writer = nullptr;
SemaphoreHandle_t s_reader_idle = nullptr;
SemaphoreHandle_t s_closed = nullptr;
std::atomic<bool> s_recording{false};
std::atomic<bool> s_reading{false};
std::atomic<bool> s_stop_reading{false};
std::atomic<bool> s_writing{false};
std::atomic<bool> s_close_requested{false};
std::atomic<uint32_t> s_captured{0};  // bytes into the ring
std::atomic<uint32_t> s_drops{0};
std::atomic<uint32_t> s_overflows{0};

bool on_overflow(i2s_chan_handle_t, i2s_event_data_t *, void *)
{
    s_overflows.fetch_add(1);
    return false;
}

void reader_task(void *)
{
    static int16_t samples[kDmaFrames];
    Cleaner cleaner;
    uint32_t seen = 0;
    while (true) {
        if (!s_reading) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            cleaner.reset();
            seen = 0;
            continue;
        }
        size_t got = 0;
        if (i2s_channel_read(s_rx, samples, sizeof(samples), &got, pdMS_TO_TICKS(200)) == ESP_OK && got > 0) {
            uint32_t count = got / sizeof(samples[0]);
            int16_t *first = samples;
            if (seen < kSettleSamples) {  // the power-on pop and settling
                const uint32_t skip = std::min(count, kSettleSamples - seen);
                seen += skip;
                first += skip;
                count -= skip;
            }
            if (count > 0) {
                cleaner.process(first, count);
                const size_t bytes = count * sizeof(samples[0]);
                if (xRingbufferSend(s_ring, first, bytes, 0) == pdTRUE) {
                    s_captured.fetch_add(bytes);
                } else {
                    s_drops.fetch_add(bytes);
                }
            }
        }
        if (s_stop_reading) {
            s_stop_reading = false;
            s_reading = false;
            xSemaphoreGive(s_reader_idle);
        }
    }
}

bool patch_header(int fd, uint32_t bytes)
{
    uint8_t header[kHeaderBytes];
    make_header(header, bytes);
    return lseek(fd, 4, SEEK_SET) == 4 && write(fd, header + 4, 4) == 4 &&
           lseek(fd, kHeaderBytes - 4, SEEK_SET) == static_cast<off_t>(kHeaderBytes - 4) &&
           write(fd, header + kHeaderBytes - 4, 4) == 4;
}

void flush_stage()
{
    if (s_fill == 0) {
        return;
    }
    s_write_error |= write(s_fd, s_stage, s_fill) != static_cast<ssize_t>(s_fill);
    s_written += s_fill - (s_first_flush ? kHeaderBytes : 0);
    s_first_flush = false;
    s_fill = 0;
}

void writer_task(void *)
{
    int64_t last_sync = 0;
    while (true) {
        if (!s_writing) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            last_sync = esp_timer_get_time();
            continue;
        }
        size_t size = 0;
        void *item = xRingbufferReceiveUpTo(s_ring, &size, pdMS_TO_TICKS(20), kChunk - s_fill);
        if (item != nullptr) {
            std::memcpy(s_stage + s_fill, item, size);
            s_fill += size;
            vRingbufferReturnItem(s_ring, item);
            if (s_fill == kChunk) {
                flush_stage();
            }
        }
        const int64_t now = esp_timer_get_time();
        if (now - last_sync >= kSyncEveryUs) {
            s_write_error |= fsync(s_fd) != 0;
            last_sync = now;
        }
        if (item == nullptr && s_close_requested) {
            flush_stage();
            s_write_error |= !patch_header(s_fd, s_written);
            s_write_error |= fsync(s_fd) != 0;
            s_write_error |= close(s_fd) != 0;
            s_fd = -1;
            s_close_requested = false;
            s_writing = false;
            xSemaphoreGive(s_closed);
        }
    }
}

bool open_channel()
{
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.dma_desc_num = kDmaBuffers;
    channel.dma_frame_num = kDmaFrames;
    if (i2s_new_channel(&channel, nullptr, &s_rx) != ESP_OK) {
        return false;
    }
    i2s_pdm_rx_config_t config = {};
    config.clk_cfg = I2S_PDM_RX_CLK_DEFAULT_CONFIG(kRate);
    config.clk_cfg.dn_sample_mode = I2S_PDM_DSR_8S;  // 1.024 MHz, as measured in F6
    config.slot_cfg = I2S_PDM_RX_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_MONO);
    config.slot_cfg.slot_mask = I2S_PDM_SLOT_LEFT;  // the right slot reads a constant (F6)
    config.gpio_cfg.clk = bsp::pin::kMicClock;
    config.gpio_cfg.din = bsp::pin::kMicData;
    i2s_event_callbacks_t callbacks = {};
    callbacks.on_recv_q_ovf = on_overflow;
    if (i2s_channel_init_pdm_rx_mode(s_rx, &config) != ESP_OK ||
        i2s_channel_register_event_callback(s_rx, &callbacks, nullptr) != ESP_OK) {
        i2s_del_channel(s_rx);
        s_rx = nullptr;
        return false;
    }
    return true;
}

void release()
{
    if (s_rx != nullptr) {
        i2s_del_channel(s_rx);
        s_rx = nullptr;
    }
    if (s_ring != nullptr) {
        vRingbufferDeleteWithCaps(s_ring);
        s_ring = nullptr;
    }
    heap_caps_free(s_stage);
    s_stage = nullptr;
}

}  // namespace

esp_err_t recorder_init()
{
    gpio_config_t power = {};
    power.pin_bit_mask = 1ULL << bsp::pin::kMicEnable;
    power.mode = GPIO_MODE_OUTPUT;
    gpio_config(&power);
    gpio_set_level(bsp::pin::kMicEnable, 0);
    s_reader_idle = xSemaphoreCreateBinary();
    s_closed = xSemaphoreCreateBinary();
    if (xTaskCreatePinnedToCore(reader_task, "voice_in", 3072, nullptr, 10, &s_reader, 1) != pdPASS ||
        xTaskCreate(writer_task, "voice_out", 4096, nullptr, 6, &s_writer) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

bool recorder_start(const char *path)
{
    if (s_recording) {
        return false;
    }
    s_stage = static_cast<uint8_t *>(heap_caps_malloc(kChunk, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    s_ring = xRingbufferCreateWithCaps(kRingBytes, RINGBUF_TYPE_BYTEBUF, MALLOC_CAP_SPIRAM);
    if (s_stage == nullptr || s_ring == nullptr || !open_channel()) {
        ESP_LOGE(kTag, "no memory or I2S channel for recording");
        release();
        return false;
    }
    s_fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0664);
    if (s_fd < 0) {
        ESP_LOGE(kTag, "couldn't create the recording's file");
        release();
        return false;
    }
    make_header(s_stage, 0);  // sizes filled in on close, or by repair() after a reset
    s_fill = kHeaderBytes;
    s_first_flush = true;
    s_written = 0;
    s_write_error = false;
    s_captured = 0;
    s_drops = 0;
    s_overflows = 0;
    s_recording = true;
    s_writing = true;
    xTaskNotifyGive(s_writer);
    gpio_set_level(bsp::pin::kMicEnable, 1);
    i2s_channel_enable(s_rx);
    s_reading = true;
    xTaskNotifyGive(s_reader);
    return true;
}

uint32_t recorder_stop()
{
    if (!s_recording) {
        return 0;
    }
    s_stop_reading = true;
    xSemaphoreTake(s_reader_idle, pdMS_TO_TICKS(2000));
    i2s_channel_disable(s_rx);
    gpio_set_level(bsp::pin::kMicEnable, 0);
    s_close_requested = true;
    const bool closed = xSemaphoreTake(s_closed, pdMS_TO_TICKS(10000)) == pdTRUE;
    const uint32_t written = s_written;
    const bool ok = closed && !s_write_error;
    ESP_LOGI(kTag, "recording closed: %u bytes, %u dropped, %u DMA overflows%s", static_cast<unsigned>(written),
             static_cast<unsigned>(s_drops.load()), static_cast<unsigned>(s_overflows.load()),
             ok ? "" : ", WRITE ERROR");
    if (closed) {
        release();
    }
    s_recording = false;
    return ok ? written : 0;
}

bool recorder_running()
{
    return s_recording;
}

uint32_t recorder_bytes()
{
    return s_captured;
}

bool repair(const char *path)
{
    const int fd = open(path, O_RDWR);
    if (fd < 0) {
        return false;
    }
    struct stat info = {};
    uint8_t size_field[4] = {};
    bool changed = false;
    if (fstat(fd, &info) == 0 && lseek(fd, kHeaderBytes - 4, SEEK_SET) == static_cast<off_t>(kHeaderBytes - 4) &&
        read(fd, size_field, 4) == 4) {
        const uint32_t stated = size_field[0] | size_field[1] << 8 | size_field[2] << 16 |
                                static_cast<uint32_t>(size_field[3]) << 24;
        const uint32_t actual = data_bytes(static_cast<size_t>(info.st_size));
        if (stated != actual) {
            changed = patch_header(fd, actual) && fsync(fd) == 0;
        }
    }
    close(fd);
    return changed;
}

}  // namespace pip::voice
