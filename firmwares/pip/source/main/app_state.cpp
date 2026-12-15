// Pip's shared state, and the wall clock.
#include "app.h"

namespace app {

QueueHandle_t s_events = nullptr;
uint8_t *s_frame = nullptr;
pip::state::PetState s_pet;
pip::focus::Timer s_timer;
uint32_t s_focus_seq = 0;
bool s_wall_valid = false;
int64_t s_wall_offset = 0;  // wall-clock epoch seconds = now_ms() / 1000 + offset
bool s_clock_pending = false;  // a synced offset waiting for the focus timer to go idle
int64_t s_pending_offset = 0;

// Notes and lists. The UI task and the phone page's web server both use them,
// always under s_book_lock.
pip::notes::Book s_book;
SemaphoreHandle_t s_book_lock = nullptr;
std::atomic<bool> s_notes_edited_on_web{false};
bool s_notes_unsaved = false;

pip::sudoku::Game s_sudoku;
bool s_sudoku_unsaved = false;
pip::state::LifeGame s_life;
bool s_life_unsaved = false;
pip::voice::VoiceSettings s_voice_settings;
// Seconds of recordings transcribed on the network task, for the main loop
// to add to this month's count.
std::atomic<uint32_t> s_voice_usage_pending{0};

pip::net::Seen s_seen;
bool s_seen_unsaved = false;    // listening met networks the Seen store on flash doesn't have yet
bool s_listen_session = false;  // a listening session whose new networks wait to be counted
uint32_t s_survey_revision = 0;
pip::state::Journal s_journal;
bool s_journal_ok = false;  // userdata is mounted: events are saved
pip::social::Encounters s_encounters;  // the Pips met (plan §4.2, Stage 1)
uint64_t s_social_id = 0;              // Pip's 64-bit BLE identity
uint16_t s_social_seed = 0;            // appearance seed
bool s_social_started = false;         // the BLE service is up (started on first use)
bool s_scan_active = false;            // a look-around is running
bool s_greet_started = false;          // the look-around's hellos are under way (Stage 1 part 2)

// Voice notes on the SD card. The phone page lists, sends and deletes them on
// the web server's task, so the recording in progress is under a lock.
bool s_card = false;  // mounted
SemaphoreHandle_t s_voice_lock = nullptr;
std::string s_recording_name;  // "" when not recording
std::string s_claimed_name;    // the note the network service is sending; "" when none
int s_battery_percent = -1;    // the last reading; -1 when unknown
// The battery's level (plan §3.6): radio work stops when it's low, and Pip
// sleeps when it's nearly empty. USB power lifts both.
pip::state::BatteryLevel s_power = pip::state::BatteryLevel::Unknown;
pip::state::BatteryReading s_battery;  // the last reading, USB power included
VoiceAddRecord s_last_add;
uint32_t s_unnamed = 0;        // for names when the clock is unknown
std::atomic<bool> s_voice_changed{false};

// A backup from the phone page, checked on the web server's task and
// restored by the main loop. Written only while s_restore_ready is false.
pip::backup::Bundle s_restore;
std::atomic<bool> s_restore_ready{false};
RTC_DATA_ATTR SleepState s_sleep;
bool s_history_unsaved = false;

uint32_t now_ms()
{
    return static_cast<uint32_t>(esp_timer_get_time() / 1000);
}

// Wall-clock epoch seconds, or 0 when the RTC time is unknown.
int64_t wall_now()
{
    return s_wall_valid ? s_wall_offset + now_ms() / 1000 : 0;
}

// The RTC holds UTC. Its time becomes a fixed offset from the monotonic clock.
void read_wall_clock()
{
    bsp::RtcTime rtc;
    if (bsp::rtc_init(bsp::sensor_bus()) != ESP_OK || bsp::rtc_read(rtc) != ESP_OK) {
        ESP_LOGW(kTag, "RTC time unknown; time away and saved focus sessions are off this session");
        return;
    }
    const int64_t epoch = pip::state::to_epoch({rtc.year, rtc.month, rtc.day, rtc.hour, rtc.minute, rtc.second});
    s_wall_offset = epoch - now_ms() / 1000;
    s_wall_valid = true;
    pip::net::set_capture_time(s_wall_offset);  // real timestamps on captures
    ESP_LOGI(kTag, "wall clock %04d-%02d-%02d %02d:%02d:%02d UTC (epoch %" PRId64 ")", rtc.year, rtc.month, rtc.day,
             rtc.hour, rtc.minute, rtc.second, epoch);
}

void adopt_wall_clock(pip::ui::Shell &shell, int64_t offset)
{
    s_wall_offset = offset;
    s_wall_valid = true;
    pip::net::set_capture_time(offset);
    shell.set_wall_clock(offset, true);
}

// A time from SNTP goes into the RTC at once. Pip's own wall clock moves only
// while no focus session or break runs, so a running one keeps its length.
void take_synced_clock(pip::ui::Shell &shell)
{
    int64_t epoch = 0;
    uint32_t at_ms = 0;
    if (!pip::net::take_clock(epoch, at_ms)) {
        return;
    }
    const int64_t offset = epoch - at_ms / 1000;
    const pip::state::CivilTime t = pip::state::from_epoch(offset + now_ms() / 1000);
    const esp_err_t written = bsp::rtc_write({t.year, t.month, t.day, t.hour, t.minute, t.second});
    if (s_wall_valid) {
        ESP_LOGI(kTag, "clock synced: Pip's clock was %+" PRId64 " s off (positive: ahead); RTC write %s",
                 s_wall_offset - offset, esp_err_to_name(written));
    } else {
        ESP_LOGI(kTag, "clock synced: the time was unknown; RTC write %s", esp_err_to_name(written));
    }
    if (s_timer.active()) {
        s_clock_pending = true;
        s_pending_offset = offset;
        ESP_LOGI(kTag, "the new time applies once the running session or break ends");
        return;
    }
    adopt_wall_clock(shell, offset);
}
#ifdef PIP_DISCHARGE_TEST
int s_pet_copy = -1;            // which copy load_pet() used; -1 when none was valid
uint32_t s_pet_loaded_seq = 0;  // the seq it loaded
#endif

}  // namespace app
