// Deep sleep and timer wakes (the indoor history, sleep pictures), and the restarts.
#include "app.h"

namespace app {

pip::state::BatteryLevel level_from_flags(uint32_t flags)
{
    return (flags & kSleepBatteryFlat) != 0 ? pip::state::BatteryLevel::Critical
           : (flags & kSleepBatteryLow) != 0 ? pip::state::BatteryLevel::Low
                                             : pip::state::BatteryLevel::Unknown;
}

uint32_t flags_for(pip::state::BatteryLevel level)
{
    uint32_t flags = 0;
    if (level == pip::state::BatteryLevel::Critical) {
        flags = kSleepBatteryLow | kSleepBatteryFlat;
    } else if (level == pip::state::BatteryLevel::Low) {
        flags = kSleepBatteryLow;
    }
    return flags;
}

uint32_t sleep_check()
{
    // FNV-1a over everything after the check field.
    const auto *bytes = reinterpret_cast<const uint8_t *>(&s_sleep) + offsetof(SleepState, timer_kind);
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < sizeof(SleepState) - offsetof(SleepState, timer_kind); ++i) {
        hash = (hash ^ bytes[i]) * 16777619u;
    }
    return hash;
}

bool sleep_state_kept()
{
    return s_sleep.magic == kSleepMagic && s_sleep.check == sleep_check();
}

const char *timer_kind_name(uint32_t kind)
{
    return kind == kTimerHistory ? "history" : kind == kTimerPicture ? "picture" : "full";
}

// Whether a timer wake at `at` should show the next sleep picture: one is
// shown, there's another to change to, and its hour or day is up.
bool picture_turn_due(int64_t at)
{
    const SleepPicture &picture = s_sleep.picture;
    const auto show = static_cast<pip::state::SleepShow>(picture.show);
    const auto change = static_cast<pip::state::PictureChange>(picture.change);
    if (!pip::state::shows_picture(show) || picture.count < 2 || picture.file[0] == '\0') {
        return false;
    }
#ifdef PIP_PICTURE_TEST
    return pip::state::change_period_s(change) > 0;
#else
    return pip::state::picture_due(change, picture.shown_at, at);
#endif
}

// Chooses the next timer wake and records it in RTC memory: the end of a
// running session or break (a full wake, to chime), else the next half hour's
// history reading (a quick wake, which may also change the sleep picture).
// min_timer_s caps it for test builds, always as a full wake. Returns the
// timer in seconds; 0 for none.
//
// s_sleep.flags says how the battery stood (plan §3.6): low, the pictures
// stop changing; nearly empty, no timer wake at all, not even a session's
// chime, so the panel isn't driven on what's left.
uint32_t arm_wake(int64_t now, int64_t focus_due, uint32_t min_timer_s)
{
    const bool flat = (s_sleep.flags & kSleepBatteryFlat) != 0;
    const bool low = (s_sleep.flags & kSleepBatteryLow) != 0;
    int64_t history_s = 0;
    if (now > 0 && !flat) {
        history_s = pip::env::seconds_to_next_slot(now) + kHistoryWakeLateS;
#ifdef PIP_HISTORY_TEST
        history_s = kHistoryTestWakeS;
#endif
#ifdef PIP_PICTURE_TEST
        history_s = kPictureTestWakeS;
#endif
    }
    // At least 1 s, so a session ending this very second still wakes Pip to chime.
    const int64_t focus_s = focus_due > 0 && now > 0 && !flat ? std::max<int64_t>(1, focus_due - now) : 0;
    int64_t timer_s = 0;
    uint32_t kind = kTimerFull;
    if (focus_s > 0 && (history_s == 0 || focus_s <= history_s)) {
        timer_s = focus_s;
    } else if (history_s > 0) {
        timer_s = history_s;
        // Not while a session runs: its sleep screen counts the minutes.
        kind = focus_due == 0 && !low && picture_turn_due(now + history_s) ? kTimerPicture : kTimerHistory;
    }
    if (min_timer_s > 0 && (timer_s == 0 || min_timer_s < timer_s)) {
        timer_s = min_timer_s;
        kind = kTimerFull;
    }
    s_sleep.focus_due = focus_due;
    s_sleep.timer_kind = kind;
    s_sleep.magic = kSleepMagic;
    s_sleep.check = sleep_check();
    return static_cast<uint32_t>(timer_s);
}

// A timer wake for the indoor history: read the SHT40 into RTC memory and
// sleep again, without board_init(), the panel or storage, so the wake stays
// short. Returns only when Pip should wake properly instead: a button is down,
// or the clock can't be read.
void history_wake()
{
    // The ext1 wake leaves the buttons routed to the RTC side, where reading
    // them as GPIOs says "pressed" (seen 2026-11-06); buttons_init() hands
    // them back to the digital side.
    if (bsp::sensor_bus_init() != ESP_OK || bsp::buttons_init() != ESP_OK) {
        return;
    }
    read_wall_clock();
    if (!s_wall_valid || bsp::buttons_read() != 0) {
        return;
    }
    pip::env::Indoor indoor;
    if (bsp::sht40_init(bsp::sensor_bus()) == ESP_OK) {
        indoor = read_indoor();
    }
    const bool recorded = pip::env::record(s_sleep.history, wall_now(), indoor);
    if (bsp::buttons_read() != 0) {
        return;  // pressed while reading: the reading is kept, and Pip wakes
    }
    s_sleep.power.history_wakes += 1;
    // The battery may have run down since Pip fell asleep: a low one stops the
    // picture wakes, a nearly empty one every timer wake (plan §3.6).
    if (bsp::fuel_gauge_init(bsp::sensor_bus()) == ESP_OK) {
        const pip::state::BatteryLevel level =
            pip::state::next_battery_level(level_from_flags(s_sleep.flags), read_battery());
        s_sleep.flags = flags_for(level);
    }
    const uint32_t timer_s = arm_wake(wall_now(), s_sleep.focus_due, 0);
    ESP_LOGI(kTag, "history wake: %s; %" PRIu32 " ms since reset; next timer %" PRIu32 " s (%s)",
             recorded ? "reading kept" : indoor.valid ? "this half hour has one" : "no reading", esp_log_timestamp(),
             timer_s, timer_kind_name(s_sleep.timer_kind));
    bsp::deep_sleep(timer_s);
}

// What the battery spent over the last sleep and its timer wakes, from the
// gauge's remaining capacity (0.1 mAh units: spike F7). On USB it charges,
// so the figure is only meaningful on battery.
void log_sleep_power(bool storage_ok)
{
    const SleepPower &power = s_sleep.power;
    bsp::FuelGaugeReading gauge;
    if (power.slept_at <= 0 || power.remaining < 0 || !s_wall_valid || bsp::fuel_gauge_read(gauge) != ESP_OK) {
        return;
    }
    const int64_t asleep_s = wall_now() - power.slept_at;
    const int used = power.remaining - gauge.remaining;  // 0.1 mAh
    const double per_hour = asleep_s > 0 ? used / 10.0 / (asleep_s / 3600.0) : 0.0;
    char line[160];
    std::snprintf(line, sizeof(line),
                  "last sleep: %" PRId64 " s, gauge %d -> %d (%.1f mAh, %.2f mAh/h), %u history wakes, %u picture "
                  "wakes",
                  asleep_s, static_cast<int>(power.remaining), gauge.remaining, used / 10.0, per_hour,
                  static_cast<unsigned>(power.history_wakes), static_cast<unsigned>(power.picture_wakes));
    ESP_LOGI(kTag, "%s", line);
#ifdef PIP_PICTURE_TEST
    if (storage_ok) {
        pip::storage::write_atomic(kPowerRecord, line);
    }
#else
    (void)storage_ok;
#endif
}

// A timer wake that turns the sleep pictures (plan §4.5): the history
// reading, then the next picture on the card drawn on the panel, then sleep
// again. Like history_wake() it skips storage, Wi-Fi and the shell, but it
// powers the board, the panel and the card. Returns only when Pip should
// wake properly instead: a button is down, or the clock can't be read.
void picture_wake()
{
    if (bsp::board_init() != ESP_OK || bsp::buttons_init() != ESP_OK) {
        return;
    }
    read_wall_clock();
    if (!s_wall_valid || bsp::buttons_read() != 0) {
        return;
    }
    pip::env::Indoor indoor;
    if (bsp::sht40_init(bsp::sensor_bus()) == ESP_OK) {
        indoor = read_indoor();
    }
    pip::env::record(s_sleep.history, wall_now(), indoor);

    SleepPicture &sleep = s_sleep.picture;
    const char *outcome = "no panel";
    auto *frame = static_cast<uint8_t *>(heap_caps_malloc(pip::gfx::kGrayFrameBytes, MALLOC_CAP_SPIRAM));
    auto *packed = static_cast<uint8_t *>(heap_caps_malloc(pip::gfx::kGrayFrameBytes, MALLOC_CAP_SPIRAM));
    if (frame != nullptr && packed != nullptr && bsp::display_init() == ESP_OK) {
        outcome = "no card";
        // The card shares SPI2 with the panel: mounted after display_init().
        if (bsp::sd_mount() == ESP_OK) {
            pip::gfx::PictureInfo info;
            size_t count = 0;
            const std::string next = pip::pictures::load_next(sleep.file, frame, info, count);
            sleep.count = static_cast<uint8_t>(std::min<size_t>(count, 255));
            bsp::sd_unmount();
            if (!next.empty() && next.size() < sizeof(sleep.file)) {
                pip::gfx::Canvas canvas(info.width, info.height, frame);
                if (static_cast<pip::state::SleepShow>(sleep.show) == pip::state::SleepShow::PictureWithPip) {
                    pip::ui::SleepView view;
                    if (bsp::fuel_gauge_init(bsp::sensor_bus()) == ESP_OK) {
                        view.battery_percent = read_battery_percent();
                    }
                    view.since = sleep.since;
                    if (sleep.outfit <= static_cast<uint8_t>(pip::pet::Outfit::Scarf)) {
                        view.outfit = static_cast<pip::pet::Outfit>(sleep.outfit);  // as Pip fell asleep
                    }
                    pip::ui::draw_sleep_badge(canvas, view);
                }
                pip::gfx::pack_gray(frame, pip::ui::picture_turn(info.portrait(), sleep.turned != 0), packed);
                outcome = bsp::display_show_gray4(packed) == ESP_OK ? "the next picture" : "the panel failed";
                std::snprintf(sleep.file, sizeof(sleep.file), "%s", next.c_str());
            } else {
                outcome = "none loaded";
            }
        }
        bsp::display_sleep();
    }
    heap_caps_free(frame);
    heap_caps_free(packed);
    // Even when it failed: try again when the next hour or day is up.
    sleep.shown_at = wall_now();
    s_sleep.power.picture_wakes += 1;
    const uint32_t timer_s = arm_wake(wall_now(), s_sleep.focus_due, 0);
    ESP_LOGI(kTag, "picture wake: %s (%u on the card); %" PRIu32 " ms since reset; next timer %" PRIu32 " s (%s)",
             outcome, static_cast<unsigned>(sleep.count), esp_log_timestamp(), timer_s,
             timer_kind_name(s_sleep.timer_kind));
    bsp::deep_sleep(timer_s);
}

// Shown while an SD update is written; drawn straight to the panel because
// the display task hasn't started yet at that point in boot.
void show_updating(const char *version)
{
    auto *frame = static_cast<uint8_t *>(heap_caps_malloc(pip::gfx::kGrayFrameBytes, MALLOC_CAP_SPIRAM));
    auto *mono = static_cast<uint8_t *>(heap_caps_malloc(pip::gfx::kMonoFrameBytes, MALLOC_CAP_SPIRAM));
    if (frame != nullptr && mono != nullptr) {
        Canvas canvas(pip::gfx::kScreenWidth, pip::gfx::kScreenHeight, frame);
        char body[160];
        std::snprintf(body, sizeof(body), "Installing firmware %s from the SD card. Please don't turn me off.",
                      version);
        pip::ui::draw_message_screen(canvas, pip::ui::Expression::Curious, "Updating...", body);
        pip::gfx::rotate180_to_mono(frame, mono, pip::gfx::kScreenWidth * pip::gfx::kScreenHeight);
        bsp::display_show_mono(mono, bsp::Refresh::MonoFull);
    }
    heap_caps_free(frame);
    heap_caps_free(mono);
}

// Saves everything, leaves the sleep screen on the panel and deep-sleeps.
// A running session or break arms a timer wake for its end; min_timer_s
// forces a timer wake no later than that (test builds). Never returns.
[[noreturn]] void go_to_sleep(pip::ui::Shell &shell, Canvas &canvas, bool storage_ok, const char *why,
                              uint32_t min_timer_s)
{
    ESP_LOGI(kTag, "going to sleep (%s); main stack: %u bytes never used", why,
             static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    stop_voice(shell);  // a recording in progress is kept
    // Nearly empty (plan §3.6): the sleep screen asks to be charged, so no
    // cover or picture is made or loaded for it, and no timer wake is armed.
    const bool flat = s_power == pip::state::BatteryLevel::Critical;
    if (!flat) {
        pip::reader::prepare_sleep(shell);  // the book's cover, when the sleep screen shows it
    }
    pip::reader::close_for_sleep(shell);  // the place, and the book's file before the card goes
    // The sleep picture, while the card is still there. The pictures take a
    // turn at each sleep, or once the hour or day is up.
    const int64_t asleep_at = s_wall_valid ? wall_now() : 0;
    const pip::state::ScreenPrefs before = shell.screen();
    const bool same_picture = before.picture == s_sleep.picture.file;
    const int64_t shown_at = same_picture ? s_sleep.picture.shown_at : 0;  // a new choice starts its time now
    const bool turn = !flat && pip::state::shows_picture(before.sleep) &&
                      (before.change == pip::state::PictureChange::EachSleep ||
                       pip::state::picture_due(before.change, shown_at, asleep_at));
    const size_t pictures = flat ? 0 : pip::pictures::prepare_sleep(shell, turn);
    pip::pictures::close_for_sleep();
    if (storage_ok && shell.take_screen_changed()) {
        save_screen(shell);  // the next picture, or a choice made just now
    }
    pip::net::shutdown(kNetShutdownMs);
    if (s_listen_session) {
        finish_listen_networks(shell, storage_ok);  // the session's new networks, counted before Pip's state is saved
    }
    save_shell_events(shell);  // nothing the shell queued for the Journal is lost to sleep
    if (s_social_started) {
        pip::social::ble::set_discoverable(false, 0, 0);  // stop advertising before the radio sleeps
        pip::social::ble::stop_scan();
    }
    if (storage_ok && s_notes_unsaved) {
        save_notes("sleep");
    }
    if (storage_ok) {
        save_pet("sleep");  // also stamps last_seen, so the next wake knows how long Pip slept
    }
    if (storage_ok && s_history_unsaved) {
        save_history();
    }
    if (storage_ok && s_sudoku_unsaved) {
        save_sudoku("sleep");
    }
    if (storage_ok && s_life_unsaved) {
        save_life("sleep");
    }
    const pip::gfx::Turn sleep_turn = shell.render_sleep(canvas, now_ms());
    pip::services::display_force_full();  // the sleep image may stay up for hours: draw it clean
    pip::services::display_submit(canvas.data(), RefreshHint::Picture, 0, sleep_turn);  // snoozing Pip is in four grays
    // What timer wakes need to turn the pictures without the shell.
    const pip::state::ScreenPrefs &after = shell.screen();
    SleepPicture &sleep = s_sleep.picture;
    const bool changed = after.picture != before.picture || !same_picture || shown_at <= 0;
    sleep.shown_at = changed ? asleep_at : shown_at;
    sleep.show = static_cast<uint8_t>(after.sleep);
    sleep.change = static_cast<uint8_t>(after.change);
    sleep.turned = after.turned ? 1 : 0;
    sleep.count = static_cast<uint8_t>(std::min<size_t>(pictures, 255));
    if (after.picture.size() >= sizeof(sleep.file)) {
        sleep.count = 0;  // too long to keep: no turns while asleep
    }
    std::snprintf(sleep.file, sizeof(sleep.file), "%s", after.picture.c_str());
    std::snprintf(sleep.since, sizeof(sleep.since), "%s", shell.asleep_since());
    sleep.outfit = static_cast<uint8_t>(shell.asleep_outfit());
    // And what the battery has now, for the next wake's summary.
    bsp::FuelGaugeReading gauge;
    s_sleep.power.slept_at = asleep_at;
    s_sleep.power.remaining = bsp::fuel_gauge_read(gauge) == ESP_OK ? gauge.remaining : -1;
    s_sleep.power.history_wakes = 0;
    s_sleep.power.picture_wakes = 0;
    if (!pip::services::display_wait_idle(5000)) {
        ESP_LOGW(kTag, "sleep screen did not finish drawing");
    }
    bsp::display_sleep();
    if (s_card) {
        bsp::sd_unmount();
    }
    const int64_t now = s_wall_valid ? wall_now() : 0;
    const int64_t focus_due = s_timer.counting() && now > 0 ? now + s_timer.remaining_s(now) : 0;
    s_sleep.flags = flags_for(s_power);  // a low battery stops picture wakes; a flat one every timer wake
    const uint32_t timer_s = arm_wake(now, focus_due, min_timer_s);
    ESP_LOGI(kTag, "next timer wake: %s", timer_s == 0 ? "none" : timer_kind_name(s_sleep.timer_kind));
    bsp::deep_sleep(timer_s);
}

// A whole-screen message from Pip, drawn through the display task, held the
// way Pip is held.
void show_message(pip::ui::Shell &shell, Canvas &canvas, pip::ui::Expression face, const char *title,
                  const char *body)
{
    const pip::gfx::Turn turn = shell.render_message(canvas, face, title, body);
    pip::services::display_submit(canvas.data(), RefreshHint::Page, 0, turn);
    pip::services::display_wait_idle(5000);
}

// Restores the backup the phone page handed over, then restarts. Nothing of
// Pip's own is saved first: that would write over what was just restored.
[[noreturn]] void restore_backup(pip::ui::Shell &shell, Canvas &canvas, bool storage_ok)
{
    ESP_LOGI(kTag, "restoring a backup: %u records%s", static_cast<unsigned>(s_restore.records.size()),
             s_restore.has_settings ? " and the settings" : "");
    show_message(shell, canvas, pip::ui::Expression::Curious, "Restoring...",
                 "Putting your backup back in place. I'll restart in a moment.");
    for (const auto &[name, contents] : s_restore.records) {
        const esp_err_t result = storage_ok ? pip::storage::replace(name.c_str(), contents) : ESP_ERR_INVALID_STATE;
        ESP_LOGI(kTag, "restored %s: %s", name.c_str(), esp_err_to_name(result));
    }
    if (s_restore.has_settings) {
        pip::net::restore_settings(s_restore.settings);
    }
    if (storage_ok && s_history_unsaved) {
        save_history();  // backups leave the history out: keep today's readings
    }
    vTaskDelay(pdMS_TO_TICKS(1000));  // the page's answer is on its way
    pip::net::shutdown(kNetShutdownMs);
    esp_restart();
}

// After a firmware upload: saves everything, then restarts into the new image,
// which confirms itself after its first frame or is rolled back.
[[noreturn]] void restart_into_update(pip::ui::Shell &shell, Canvas &canvas, bool storage_ok)
{
    ESP_LOGI(kTag, "restarting into the uploaded firmware");
    pip::reader::close_for_sleep(shell);
    pip::pictures::close_for_sleep();
    if (storage_ok) {
        if (s_notes_unsaved) {
            save_notes("update");
        }
        save_pet("update");
        if (s_history_unsaved) {
            save_history();
        }
        if (s_sudoku_unsaved) {
            save_sudoku("update");
        }
        if (s_life_unsaved) {
            save_life("update");
        }
    }
    show_message(shell, canvas, pip::ui::Expression::Happy, "Updated!",
                 "Restarting into the new firmware. If it doesn't start properly, I'll come back as I am now.");
    pip::net::shutdown(kNetShutdownMs);
    esp_restart();
}

}  // namespace app
