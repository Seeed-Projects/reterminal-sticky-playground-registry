// PCAP capture to the card (docs/ARCHITECTURE_PLAN.md §4.3's "Capture"), built
// on the Phase 2 F2 path: the receive callback copies each kept frame into a
// PSRAM ring, and a writer task appends PCAP records (radiotap header, then the
// frame) to the card in whole 32 KB chunks from internal DMA RAM (the F1 rule),
// fsyncing every couple of seconds. Files rotate at a size cap.
//
// A capture only ever writes down frames already in the air. Nothing is
// transmitted. The files hold other devices' traffic, so they stay on the card
// and behind the phone page's PIN; the serial log carries counts only, never a
// name, an address or a frame's contents. The byte layout lives in pcap.cpp,
// which the host tests check against Wireshark and tshark.
#include <atomic>
#include <cstdio>
#include <cstring>

#include <sys/stat.h>
#include <unistd.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/ringbuf.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "internal.h"
#include "pip/net/listen.h"
#include "pip/net/pcap.h"

namespace pip::net {
namespace {

constexpr char kTag[] = "capture";
constexpr size_t kRingBytes = 512 * 1024;      // PSRAM; F2 never filled 1% of it
constexpr size_t kChunk = 32 * 1024;           // internal DMA RAM: sector-aligned writes
constexpr int64_t kSyncEveryUs = 2 * 1000000LL;
constexpr uint64_t kFileBytes = 4 * 1024 * 1024;  // rotate past this
constexpr int kMaxFiles = 16;                     // at most this many files a session: ~64 MB
constexpr uint32_t kMaxFrame = 2342;              // a whole 802.11 frame

// The ring item: this header, then the frame's bytes.
struct Meta {
    int64_t time_us;  // esp_timer time when heard
    uint16_t length;
    int8_t rssi;
    uint8_t channel;  // the frame's own receive channel
};

// --- shared state ---------------------------------------------------------------

std::atomic<bool> s_active{false};   // feed pushes only while true
std::atomic<int> s_feeders{0};       // feed calls in flight, so stop can wait them out
std::atomic<int64_t> s_offset_s{0};  // epoch seconds = esp_timer seconds + this

CaptureFilter s_filter = CaptureFilter::All;
uint8_t s_target[6] = {};
uint8_t s_channel = 0;  // the pinned channel for the status (0 while hopping)

RingbufHandle_t s_ring = nullptr;
uint8_t *s_stage = nullptr;  // 32 KB, internal DMA RAM
size_t s_fill = 0;
TaskHandle_t s_writer = nullptr;
SemaphoreHandle_t s_done = nullptr;
std::atomic<bool> s_close{false};

FILE *s_file = nullptr;
char s_dir[64] = {};
uint64_t s_tag = 0;        // groups a session's rotated files
int s_seq = 0;            // the current file's number
uint64_t s_file_bytes = 0;

// Counters (the writer task owns records/bytes/files/error; the callback owns dropped).
std::atomic<uint32_t> s_records{0};
std::atomic<uint32_t> s_dropped{0};
std::atomic<uint64_t> s_bytes{0};
std::atomic<uint16_t> s_files{0};
std::atomic<bool> s_error{false};

// --- the staging buffer, written out in whole 32 KB chunks ----------------------

void flush_stage()
{
    if (s_fill == 0 || s_file == nullptr) {
        return;
    }
    if (std::fwrite(s_stage, 1, s_fill, s_file) != s_fill) {
        s_error = true;
    }
    s_fill = 0;
}

void stage(const void *data, size_t length)
{
    const auto *bytes = static_cast<const uint8_t *>(data);
    while (length > 0) {
        const size_t take = std::min(length, kChunk - s_fill);
        std::memcpy(s_stage + s_fill, bytes, take);
        s_fill += take;
        bytes += take;
        length -= take;
        if (s_fill == kChunk) {
            flush_stage();
        }
    }
}

// Opens the next file and writes its PCAP global header. False on failure.
bool open_file()
{
    char path[96];
    // Don't clobber a file already on the card (a repeated tag across boots
    // without a clock): step past any that exist.
    struct stat info;
    for (int guard = 0; guard < kMaxFiles * 4; ++guard) {
        std::snprintf(path, sizeof(path), "%s/c%llu-%d.pcap", s_dir, static_cast<unsigned long long>(s_tag), s_seq);
        if (stat(path, &info) != 0) {
            break;
        }
        ++s_seq;
    }
    s_file = std::fopen(path, "wb");
    if (s_file == nullptr) {
        ESP_LOGE(kTag, "couldn't open a capture file");
        s_error = true;
        return false;
    }
    std::setvbuf(s_file, nullptr, _IONBF, 0);  // we buffer in the 32 KB stage ourselves
    s_file_bytes = 0;
    uint8_t header[kPcapGlobalHeaderBytes];
    pcap_global_header(header);
    stage(header, sizeof(header));
    s_bytes += sizeof(header);
    s_file_bytes += sizeof(header);
    s_files = static_cast<uint16_t>(s_seq + 1);
    return true;
}

void close_file()
{
    flush_stage();
    if (s_file != nullptr) {
        fsync(fileno(s_file));
        std::fclose(s_file);
        s_file = nullptr;
    }
}

// Rotates to a new file once the current one passes the cap; stops at the file
// limit. Returns false when no file is open to write to.
bool ready_for(size_t more)
{
    if (s_file == nullptr) {
        return false;
    }
    if (s_file_bytes + more <= kFileBytes) {
        return true;
    }
    close_file();
    if (s_seq + 1 >= kMaxFiles) {
        s_active = false;  // the callback stops queueing; the session is full
        return false;
    }
    ++s_seq;
    return open_file();
}

void write_record(const Meta &meta, const uint8_t *frame)
{
    const int64_t wall_us = s_offset_s.load() * 1000000 + meta.time_us;
    const size_t payload = kRadiotapBytes + meta.length;
    if (!ready_for(kPcapRecordHeaderBytes + payload)) {
        return;
    }
    uint8_t record[kPcapRecordHeaderBytes];
    uint8_t radiotap[kRadiotapBytes];
    pcap_record_header(record, wall_us, static_cast<uint32_t>(payload));
    radiotap_header(radiotap, meta.channel, meta.rssi);
    stage(record, sizeof(record));
    stage(radiotap, sizeof(radiotap));
    stage(frame, meta.length);
    const uint64_t wrote = sizeof(record) + sizeof(radiotap) + meta.length;
    s_bytes += wrote;
    s_file_bytes += wrote;
    ++s_records;
}

void writer_task(void *)
{
    int64_t last_sync = 0;
    while (true) {
        size_t size = 0;
        auto *item = static_cast<uint8_t *>(xRingbufferReceive(s_ring, &size, pdMS_TO_TICKS(20)));
        if (item != nullptr) {
            Meta meta;
            std::memcpy(&meta, item, sizeof(meta));
            write_record(meta, item + sizeof(meta));
            vRingbufferReturnItem(s_ring, item);
        }
        const int64_t now = esp_timer_get_time();
        if (s_file != nullptr && now - last_sync >= kSyncEveryUs) {
            flush_stage();
            fsync(fileno(s_file));
            last_sync = now;
        }
        if (item == nullptr && s_close.load()) {
            close_file();
            xSemaphoreGive(s_done);
            s_writer = nullptr;
            vTaskDelete(nullptr);
        }
    }
}

}  // namespace

void capture_set_wall_offset(int64_t offset_seconds)
{
    s_offset_s = offset_seconds;
}

bool capture_start(const char *dir, CaptureFilter filter, const uint8_t target[6], int channel)
{
    if (s_active.load() || s_ring != nullptr) {
        return false;  // already capturing
    }
    mkdir(dir, 0775);
    std::snprintf(s_dir, sizeof(s_dir), "%s", dir);
    s_filter = filter;
    std::memcpy(s_target, target != nullptr ? target : s_target, target != nullptr ? 6 : 0);
    if (target == nullptr) {
        std::memset(s_target, 0, sizeof(s_target));
    }
    s_channel = static_cast<uint8_t>(channel >= kHopFirst && channel <= kHopLast ? channel : 0);
    // The file tag: the wall epoch when Pip has a clock (so the name and the
    // phone page's time mean something), else uptime seconds.
    const int64_t offset = s_offset_s.load();
    s_tag = static_cast<uint64_t>((offset != 0 ? offset : 0) + esp_timer_get_time() / 1000000);
    s_seq = 0;
    s_records = 0;
    s_dropped = 0;
    s_bytes = 0;
    s_files = 0;
    s_error = false;
    s_close = false;
    s_fill = 0;

    s_stage = static_cast<uint8_t *>(heap_caps_malloc(kChunk, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    s_ring = xRingbufferCreateWithCaps(kRingBytes, RINGBUF_TYPE_NOSPLIT, MALLOC_CAP_SPIRAM);
    if (s_done == nullptr) {
        s_done = xSemaphoreCreateBinary();
    }
    if (s_stage == nullptr || s_ring == nullptr || s_done == nullptr || !open_file()) {
        close_file();
        if (s_ring != nullptr) {
            vRingbufferDeleteWithCaps(s_ring);
            s_ring = nullptr;
        }
        heap_caps_free(s_stage);
        s_stage = nullptr;
        return false;
    }
    if (xTaskCreate(writer_task, "cap_writer", 4096, nullptr, 5, &s_writer) != pdPASS) {
        close_file();
        vRingbufferDeleteWithCaps(s_ring);
        s_ring = nullptr;
        heap_caps_free(s_stage);
        s_stage = nullptr;
        return false;
    }
    s_active = true;
    ESP_LOGI(kTag, "capture started: filter %d", static_cast<int>(filter));
    return true;
}

void capture_feed(const uint8_t *frame, size_t length, int channel, int rssi, int64_t time_us)
{
    if (!s_active.load()) {
        return;
    }
    s_feeders.fetch_add(1);
    if (!s_active.load() || s_ring == nullptr) {
        s_feeders.fetch_sub(1);
        return;
    }
    if (length > kMaxFrame || !capture_keep(frame, length, s_filter, s_target)) {
        s_feeders.fetch_sub(1);
        return;
    }
    const Meta meta{time_us, static_cast<uint16_t>(length), static_cast<int8_t>(rssi),
                    static_cast<uint8_t>(channel >= 0 && channel < kChannelSlots ? channel : 0)};
    void *slot = nullptr;
    if (xRingbufferSendAcquire(s_ring, &slot, sizeof(meta) + length, 0) == pdTRUE && slot != nullptr) {
        std::memcpy(slot, &meta, sizeof(meta));
        std::memcpy(static_cast<uint8_t *>(slot) + sizeof(meta), frame, length);
        xRingbufferSendComplete(s_ring, slot);
    } else {
        s_dropped.fetch_add(1);
    }
    s_feeders.fetch_sub(1);
}

void capture_tune(int channel)
{
    s_channel = static_cast<uint8_t>(channel >= kHopFirst && channel <= kHopLast ? channel : 0);
}

bool capturing()
{
    return s_ring != nullptr;
}

void capture_status(CaptureStatus &out)
{
    out.active = s_active.load();
    out.filter = s_filter;
    out.channel = s_channel;
    out.records = s_records.load();
    out.dropped = s_dropped.load();
    out.bytes = s_bytes.load();
    out.files = s_files.load();
    out.error = s_error.load();
}

void capture_stop()
{
    if (s_ring == nullptr) {
        return;
    }
    s_active = false;
    while (s_feeders.load() > 0) {  // let any in-flight feed finish before the ring goes
        vTaskDelay(1);
    }
    s_close = true;
    xSemaphoreTake(s_done, pdMS_TO_TICKS(5000));
    vRingbufferDeleteWithCaps(s_ring);
    s_ring = nullptr;
    heap_caps_free(s_stage);
    s_stage = nullptr;
    ESP_LOGI(kTag, "capture stopped: %u frames, %u files, %u dropped%s", static_cast<unsigned>(s_records.load()),
             static_cast<unsigned>(s_files.load()), static_cast<unsigned>(s_dropped.load()),
             s_error.load() ? " (write error)" : "");
}

}  // namespace pip::net
