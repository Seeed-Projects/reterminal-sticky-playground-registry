// Test builds' device code: storage stress, the flat-battery test and the hopping test.
#include "app.h"

namespace app {
#ifdef PIP_HOP_TEST
// Hopping detection test build (F3's last open question, plan §4.2): runs
// listen sessions back to back, hopping channels 1-11 as the Listen view
// does, and logs how long each took to hear a Pwnagotchi, with the wall time
// to line up with the lab peer's own hopping (tools/lab_hop.sh). The
// Pwnagotchis it hears stay out of the encounter journal; networks new to Pip
// still count in the Journal, as in any Listen session. Counts only.
constexpr uint32_t kHopTrialMaxMs = 60000;  // a trial that hears nothing ends here
constexpr uint32_t kHopTrialGapMs = 2000;   // radio off between trials
struct HopTest {
    int trial = 0;
    bool asked = false;     // a session was requested
    uint32_t started = 0;   // when the session was first seen running; 0 until then
    uint32_t next_at = 10000;  // the first trial waits for boot's own jobs
};
HopTest s_hop;

void hop_test_tick(const pip::net::Status &status)
{
    const uint32_t now = now_ms();
    if (!s_hop.asked) {
        if (status.activity == pip::net::Activity::Off && static_cast<int32_t>(now - s_hop.next_at) >= 0) {
            ++s_hop.trial;
            s_hop.asked = true;
            s_hop.started = 0;
            pip::net::request_listen(0);  // hop 1-11
        }
        return;
    }
    static pip::net::Listening heard;  // not on the main stack
    heard = pip::net::listening();
    if (!heard.running) {
        return;  // still starting (or just stopped)
    }
    if (s_hop.started == 0) {
        s_hop.started = now;
    }
    const uint32_t elapsed = now - s_hop.started;
    if (heard.pwn_seen > 0 || elapsed >= kHopTrialMaxMs) {
        ESP_LOGI(kTag, "HOPTEST trial %d: %s after %" PRIu32 " ms, wall %" PRId64 ", %" PRIu32 " frames", s_hop.trial,
                 heard.pwn_seen > 0 ? "heard" : "not heard", elapsed, s_wall_valid ? wall_now() : 0,
                 static_cast<uint32_t>(heard.frames));
        pip::net::request_listen_stop();
        s_hop.asked = false;
        s_hop.next_at = now + kHopTrialGapMs;
    }
}
#endif
#ifdef PIP_STORAGE_STRESS
// Torture-test build: save as fast as possible while the host resets the
// board at random moments; every boot must still load a valid copy.
[[noreturn]] void storage_stress()
{
    ESP_LOGW(kTag, "STORAGE STRESS BUILD: saving continuously");
    while (true) {
        ++s_pet.tickles;
        save_pet("stress");
    }
}
#endif
#ifdef PIP_DISCHARGE_TEST
// Flat-battery test build (Phase 1's power-cut criterion, and spike F7's
// full-discharge check; docs/PHASE1_LOG.md). The battery can't be reached and
// the power latch can't switch the board off on battery, so the battery
// running flat is the power cut: on battery Pip saves pet.json continuously
// until it dies, and every minute appends the gauge's reading to
// discharge.txt in userdata. Every boot, brown-out resets near the end
// included, appends what it loaded first. The SD card is never touched, so a
// dying battery can't damage it. On USB it prints the log over serial and
// waits for USB to be unplugged. tools/discharge_check.py reads the log.
// Low-battery handling never runs here: this path ends before the main loop.
constexpr char kDischargeLog[] = "discharge.txt";
constexpr int64_t kDischargeEveryUs = 60LL * 1000 * 1000;

void test_screen(const char *title, const char *body)
{
    auto *frame = static_cast<uint8_t *>(heap_caps_malloc(pip::gfx::kGrayFrameBytes, MALLOC_CAP_SPIRAM));
    auto *mono = static_cast<uint8_t *>(heap_caps_malloc(pip::gfx::kMonoFrameBytes, MALLOC_CAP_SPIRAM));
    if (frame != nullptr && mono != nullptr) {
        Canvas canvas(pip::gfx::kScreenWidth, pip::gfx::kScreenHeight, frame);
        pip::ui::draw_message_screen(canvas, pip::ui::Expression::Curious, title, body);
        pip::gfx::rotate180_to_mono(frame, mono, pip::gfx::kScreenWidth * pip::gfx::kScreenHeight);
        bsp::display_show_mono(mono, bsp::Refresh::MonoFull);
    }
    heap_caps_free(frame);
    heap_caps_free(mono);
}

void discharge_append(const char *line)
{
    pip::storage::append(kDischargeLog, std::string(line) + "\n");
}

// Logs the record over serial; returns its line count.
int discharge_print()
{
    int lines = 0;
    if (FILE *in = std::fopen(pip::storage::path_for(kDischargeLog).c_str(), "r")) {
        char buf[200];
        while (std::fgets(buf, sizeof(buf), in) != nullptr) {
            ++lines;
            buf[std::strcspn(buf, "\r\n")] = '\0';
            ESP_LOGI(kTag, "DISCHARGE record: %s", buf);
            if (lines % 50 == 0) {
                vTaskDelay(1);  // let the console and the idle task keep up
            }
        }
        std::fclose(in);
    }
    return lines;
}

[[noreturn]] void discharge_test(bool boot_saved)
{
    ESP_ERROR_CHECK(bsp::display_init());
    const bool gauge = bsp::fuel_gauge_init(bsp::sensor_bus()) == ESP_OK;
    char line[200];
    std::snprintf(line, sizeof(line),
                  "boot wall=%" PRId64 " loaded=%" PRIu32 " copy=%d boot_save=%" PRIu32 " saved=%d boots=%" PRIu32
                  " notes=%u journal=%u usb=%d reset=%d",
                  s_wall_valid ? wall_now() : 0, s_pet_loaded_seq, s_pet_copy, s_pet.seq, boot_saved ? 1 : 0,
                  s_pet.boots, static_cast<unsigned>(s_book.entries.size()),
                  static_cast<unsigned>(s_journal.events.size()), bsp::external_power() ? 1 : 0,
                  static_cast<int>(esp_reset_reason()));
    ESP_LOGW(kTag, "DISCHARGE TEST BUILD: %s", line);
    discharge_append(line);
    char body[220];
    if (bsp::external_power()) {
        const int lines = discharge_print();
        ESP_LOGI(kTag, "DISCHARGE %d line(s) in the record; on USB, waiting", lines);
        std::snprintf(body, sizeof(body),
                      "Unplug USB to start. I'll keep saving until my battery is empty and I go dark. Then plug "
                      "me in again. (%d lines so far.)",
                      lines);
        test_screen("Battery test", body);
        while (bsp::external_power()) {
            vTaskDelay(pdMS_TO_TICKS(200));
        }
        discharge_append("start on battery");
        ESP_LOGI(kTag, "DISCHARGE USB unplugged: running until the battery is empty");
    }
    test_screen("Battery test",
                "Running until my battery is empty. Leave me unplugged until the screen stops changing and I don't "
                "wake for OK. Then plug me in again.");

    const int64_t started = esp_timer_get_time();
    int64_t next_reading = started;
    int shown_tens = -1;
    while (true) {
        const int64_t now = esp_timer_get_time();
        if (now >= next_reading) {
            next_reading += kDischargeEveryUs;
            bsp::FuelGaugeReading reading;
            if (gauge && bsp::fuel_gauge_read(reading) == ESP_OK) {
                std::snprintf(line, sizeof(line),
                              "t=%" PRId64 " pct=%d mv=%d ma10=%d rem=%d temp=%.1f seq=%" PRIu32 " usb=%d",
                              (now - started) / 1000000, reading.percent, reading.millivolts,
                              reading.average_milliamps, reading.remaining, reading.temperature_c, s_pet.seq,
                              bsp::external_power() ? 1 : 0);
                discharge_append(line);
                ESP_LOGI(kTag, "DISCHARGE %s", line);
                // The screen says how far it has got, each 10% down to 10%.
                const int tens = reading.percent / 10;
                if (tens != shown_tens && reading.percent >= 10) {
                    shown_tens = tens;
                    std::snprintf(body, sizeof(body),
                                  "Running until my battery is empty: %d%%, %d.%02d V after %d min. Leave me "
                                  "unplugged until I go dark, then plug me in again.",
                                  reading.percent, reading.millivolts / 1000, (reading.millivolts % 1000) / 10,
                                  static_cast<int>((now - started) / 60000000));
                    test_screen("Battery test", body);
                }
            }
            if (bsp::external_power()) {
                discharge_append("usb plugged in: stopped");
                ESP_LOGI(kTag, "DISCHARGE USB plugged in: stopped");
                test_screen("Battery test", "USB is plugged in, so the test has stopped.");
                while (true) {
                    vTaskDelay(portMAX_DELAY);
                }
            }
        }
        ++s_pet.tickles;
        save_pet("stress");
        vTaskDelay(1);  // the idle task runs, so the task watchdog stays quiet
    }
}
#endif

}  // namespace app
