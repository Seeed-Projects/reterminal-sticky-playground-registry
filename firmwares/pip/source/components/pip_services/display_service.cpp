#include "pip/services/display_service.h"

#include <algorithm>
#include <cinttypes>
#include <cstring>
#include <utility>

#include "bsp_sticky/display.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pip/gfx/canvas.h"
#include "pip/gfx/frame.h"

namespace pip::services {
namespace {

using ui::PanelMode;
using ui::RefreshHint;

constexpr char kTag[] = "display";
constexpr EventBits_t kIdleBit = BIT0;
constexpr uint32_t kTaskStack = 4096;
constexpr UBaseType_t kTaskPriority = 4;  // below input (5); the panel mostly waits on BUSY
constexpr uint32_t kCleanupQuietMs = 3000;  // clear ghosting after this long without a new frame

TaskHandle_t s_task = nullptr;
SemaphoreHandle_t s_lock = nullptr;
EventGroupHandle_t s_events = nullptr;

// Guarded by s_lock.
uint8_t *s_pending = nullptr;
bool s_has_pending = false;
RefreshHint s_pending_hint = RefreshHint::None;
gfx::Turn s_pending_turn = gfx::Turn::Landscape;
uint32_t s_pending_input_at = 0;
uint32_t s_pending_merged = 0;  // older undrawn frames this one replaced

// Display task only.
uint8_t *s_work = nullptr;
uint8_t *s_mono = nullptr;
uint8_t *s_gray = nullptr;
ui::RefreshPolicy s_policy;
volatile bool s_force_full = false;
bool s_mono_on_screen = false;  // s_mono holds what the panel shows

uint32_t now_ms()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

void draw(const uint8_t *frame, RefreshHint hint, gfx::Turn turn, uint32_t input_at, uint32_t merged)
{
    if (s_force_full) {
        s_force_full = false;
        s_policy.force_full();
    }
    const PanelMode mode = s_policy.choose(hint);
    const int64_t start = esp_timer_get_time();
    if (mode == PanelMode::Gray4) {
        gfx::pack_gray(frame, turn, s_gray);
    } else {
        gfx::pack_mono(frame, turn, s_mono);
    }
    const int64_t converted = esp_timer_get_time();
    esp_err_t result = ESP_OK;
    switch (mode) {
    case PanelMode::Gray4:
        result = bsp::display_show_gray4(s_gray);
        break;
    case PanelMode::MonoFull:
        result = bsp::display_show_mono(s_mono, bsp::Refresh::MonoFull);
        break;
    case PanelMode::MonoPartial:
        result = bsp::display_show_mono(s_mono, bsp::Refresh::MonoPartial);
        break;
    }
    const int64_t done = esp_timer_get_time();
    s_mono_on_screen = mode != PanelMode::Gray4 && result == ESP_OK;
    const uint32_t convert_us = static_cast<uint32_t>(converted - start);
    const uint32_t panel_ms = static_cast<uint32_t>((done - converted) / 1000);
    if (input_at != 0) {
        ESP_LOGI(kTag, "%s: convert %" PRIu32 " us, panel %" PRIu32 " ms, merged %" PRIu32
                       ", input to screen %" PRIu32 " ms, %s",
                 ui::panel_mode_name(mode), convert_us, panel_ms, merged, now_ms() - input_at, esp_err_to_name(result));
    } else {
        ESP_LOGI(kTag, "%s: convert %" PRIu32 " us, panel %" PRIu32 " ms, merged %" PRIu32 ", %s",
                 ui::panel_mode_name(mode), convert_us, panel_ms, merged, esp_err_to_name(result));
    }
}

// Redraws what is already on screen with a full refresh to clear ghosting.
void clean_up_ghosting()
{
    xEventGroupClearBits(s_events, kIdleBit);
    const int64_t start = esp_timer_get_time();
    const esp_err_t result = bsp::display_show_mono(s_mono, bsp::Refresh::MonoFull);
    s_policy.cleanup_done();
    ESP_LOGI(kTag, "mono_full (quiet cleanup): panel %" PRIu32 " ms, %s",
             static_cast<uint32_t>((esp_timer_get_time() - start) / 1000), esp_err_to_name(result));
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_has_pending) {
        xEventGroupSetBits(s_events, kIdleBit);
    }
    xSemaphoreGive(s_lock);
}

void display_task(void *)
{
    while (true) {
        // While ghosting is owed, wait only for a quiet spell; otherwise sleep until a frame arrives.
        const bool cleanup_due = s_policy.cleanup_due() && s_mono_on_screen;
        const TickType_t wait = cleanup_due ? pdMS_TO_TICKS(kCleanupQuietMs) : portMAX_DELAY;
        if (ulTaskNotifyTake(pdTRUE, wait) == 0) {
            if (cleanup_due) {
                clean_up_ghosting();
            }
            continue;
        }
        while (true) {
            xSemaphoreTake(s_lock, portMAX_DELAY);
            if (!s_has_pending) {
                xEventGroupSetBits(s_events, kIdleBit);
                xSemaphoreGive(s_lock);
                break;
            }
            std::swap(s_pending, s_work);
            const RefreshHint hint = s_pending_hint;
            const gfx::Turn turn = s_pending_turn;
            const uint32_t input_at = s_pending_input_at;
            const uint32_t merged = s_pending_merged;
            s_has_pending = false;
            s_pending_hint = RefreshHint::None;
            s_pending_input_at = 0;
            s_pending_merged = 0;
            xSemaphoreGive(s_lock);

            draw(s_work, hint, turn, input_at, merged);
        }
    }
}

}  // namespace

esp_err_t display_service_start()
{
    if (s_task != nullptr) {
        return ESP_OK;
    }
    s_pending = static_cast<uint8_t *>(heap_caps_malloc(gfx::kGrayFrameBytes, MALLOC_CAP_SPIRAM));
    s_work = static_cast<uint8_t *>(heap_caps_malloc(gfx::kGrayFrameBytes, MALLOC_CAP_SPIRAM));
    s_gray = static_cast<uint8_t *>(heap_caps_malloc(gfx::kGrayFrameBytes, MALLOC_CAP_SPIRAM));
    s_mono = static_cast<uint8_t *>(heap_caps_malloc(gfx::kMonoFrameBytes, MALLOC_CAP_SPIRAM));
    s_lock = xSemaphoreCreateMutex();
    s_events = xEventGroupCreate();
    ESP_RETURN_ON_FALSE(s_pending && s_work && s_gray && s_mono && s_lock && s_events, ESP_ERR_NO_MEM, kTag,
                        "display buffers");
    xEventGroupSetBits(s_events, kIdleBit);
    ESP_RETURN_ON_FALSE(xTaskCreate(display_task, "display", kTaskStack, nullptr, kTaskPriority, &s_task) == pdPASS,
                        ESP_ERR_NO_MEM, kTag, "display task");
    return ESP_OK;
}

void display_submit(const uint8_t *frame, RefreshHint hint, uint32_t input_at_ms, gfx::Turn turn)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_has_pending) {
        ++s_pending_merged;
    }
    std::memcpy(s_pending, frame, gfx::kGrayFrameBytes);
    if (turn != s_pending_turn) {
        hint = std::max(hint, RefreshHint::Page);  // everything moved
        s_pending_turn = turn;
    }
    s_pending_hint = std::max(s_pending_hint, hint);
    if (input_at_ms != 0 && (s_pending_input_at == 0 || input_at_ms < s_pending_input_at)) {
        s_pending_input_at = input_at_ms;
    }
    s_has_pending = true;
    xEventGroupClearBits(s_events, kIdleBit);
    xSemaphoreGive(s_lock);
    xTaskNotifyGive(s_task);
}

void display_force_full()
{
    s_force_full = true;
}

bool display_wait_idle(uint32_t timeout_ms)
{
    const EventBits_t bits = xEventGroupWaitBits(s_events, kIdleBit, pdFALSE, pdTRUE, pdMS_TO_TICKS(timeout_ms));
    return (bits & kIdleBit) != 0;
}

}  // namespace pip::services
