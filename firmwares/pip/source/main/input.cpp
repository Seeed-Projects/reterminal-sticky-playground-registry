// The input task: buttons and touch, turned into events for the UI.
#include "app.h"

namespace app {

// Polls buttons and touch, turns them into events, and queues them for the UI.
// Runs on its own task so input keeps flowing while the panel refreshes.
void input_task(void *has_touch_arg)
{
    const bool has_touch = has_touch_arg != nullptr;
    // As on Seeed's firmware: hold OK to talk, hold Up and Down together to
    // sleep; holding Up alone steps back.
    pip::input::ButtonPad buttons;
    // Every finger on its own (2026-12-15): two players tapping at once on
    // the life counter were one finger jumping between them.
    using pip::input::MultiTouch;
    MultiTouch touch;
    pip::input::Contact contacts[MultiTouch::kMaxFingers];
    int contact_count = 0;
    int fingers_logged = 0;  // the most fingers down at once in this touch, as logged
    uint16_t max_x = 0;
    uint16_t max_y = 0;
    bsp::touch_range(max_x, max_y);
    uint32_t next_touch_poll = 0;
    uint32_t last_report = 0;
    uint32_t next_stats_log = kTouchStatsLogMs;
    uint32_t last_touch_activity = 0;

    TickType_t wake = xTaskGetTickCount();
    while (true) {
        const uint32_t now = now_ms();
        const uint8_t held = bsp::buttons_read();
        Event events[pip::input::ButtonPad::kMaxEvents];
        const int count = buttons.update((held & bsp::kButtonUp) != 0, (held & bsp::kButtonDown) != 0,
                                         (held & bsp::kButtonOk) != 0, now, events);
        for (int i = 0; i < count; ++i) {
            xQueueSend(s_events, &events[i], 0);
        }
        if (has_touch && static_cast<int32_t>(now - next_touch_poll) >= 0) {
            next_touch_poll = now + kTouchPollMs;
            bsp::TouchSample sample;
            if (bsp::touch_poll(sample) == ESP_OK && sample.fresh) {
                contact_count = 0;
                for (int i = 0; i < sample.count && i < MultiTouch::kMaxFingers; ++i) {
                    const bsp::TouchPoint &raw = sample.points[i];
                    const pip::gfx::Point point = pip::input::map_touch(raw.raw_x, raw.raw_y, max_x, max_y);
                    contacts[contact_count++] = {raw.id, point.x, point.y};
                }
                last_report = now;
            } else if (contact_count > 0 && now - last_report > kTouchStaleMs) {
                contact_count = 0;  // the release report was missed
            }
            if (contact_count > 1 && contact_count > fingers_logged) {
                fingers_logged = contact_count;
                ESP_LOGI(kTag, "touch: %d fingers down", contact_count);
            } else if (contact_count == 0) {
                fingers_logged = 0;
            }
            Event events[MultiTouch::kMaxEvents];
            const int made = touch.update(contacts, contact_count, now, events);
            for (int i = 0; i < made; ++i) {
                const Event &event = events[i];
                ESP_LOGI(kTag, "touch %s from (%d,%d), %u px in %u ms", pip::input::kind_name(event.kind), event.x,
                         event.y, event.travel, event.held_ms);
                xQueueSend(s_events, &event, 0);
            }
            if (const uint32_t held = touch.take_hold_ms()) {
                ESP_LOGI(kTag, "touch: a long touch let go after %" PRIu32 " ms", held);
            }
        }
        if (has_touch && static_cast<int32_t>(now - next_stats_log) >= 0) {
            // Bring-up diagnostics: log controller counters only when something happened.
            next_stats_log = now + kTouchStatsLogMs;
            const bsp::TouchStats stats = bsp::touch_stats();
            const uint32_t activity = stats.ready_reports + stats.errors + stats.int_edges;
            if (activity != last_touch_activity) {
                last_touch_activity = activity;
                ESP_LOGI(kTag, "touch stats: polls %" PRIu32 ", ready %" PRIu32 ", touching %" PRIu32
                         ", two or more %" PRIu32 ", errors %" PRIu32 ", INT edges %" PRIu32 ", last status 0x%02x",
                         stats.polls, stats.ready_reports, stats.touching_reports, stats.multi_reports, stats.errors,
                         stats.int_edges, stats.last_status);
            }
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(kInputPollMs));
    }
}

}  // namespace app
