#pragma once

// Pip's application layer on the device (firmware/main): what its files share.
// main.cpp runs app_main(); each other file is one area (see FILES in the split).
// Everything here was one anonymous namespace in main.cpp until 2026-11-19.

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cinttypes>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include "bsp_sticky/board.h"
#include "bsp_sticky/buttons.h"
#include "bsp_sticky/buzzer.h"
#include "bsp_sticky/display.h"
#include "bsp_sticky/fuel_gauge.h"
#include "bsp_sticky/power.h"
#include "bsp_sticky/rtc.h"
#include "bsp_sticky/sdcard.h"
#include "bsp_sticky/sht40.h"
#include "bsp_sticky/touch.h"
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "pip/backup/backup.h"
#include "pip/env/history.h"
#include "pip/env/weather.h"
#include "pip/focus/timer.h"
#include "pip/gfx/canvas.h"
#include "pip/gfx/frame.h"
#include "pip/input/trackers.h"
#include "pip/net/net.h"
#include "pip/notes/notes.h"
#include "pip/pet/engine.h"
#include "pip/pet/outfit.h"
#include "pip/services/display_service.h"
#include "pip/social/ble.h"
#include "pip/social/encounters.h"
#include "pip/social/stage1.h"
#include "pip/state/battery.h"
#include "pip/state/clock.h"
#include "pip/state/journal.h"
#include "pip/state/pet_state.h"
#include "pip/storage/storage.h"
#include "pip/state/life.h"
#include "pip/state/screen.h"
#include "pip/sudoku/game.h"
#include "pip/ui/screens.h"
#include "pip/ui/shell.h"
#include "pip/update/update.h"
#include "pip/voice/recorder.h"
#include "pip/voice/voice.h"
#include "pictures.h"
#include "reader.h"

namespace app {


using pip::gfx::Canvas;
using pip::input::Button;
using pip::input::Event;
using pip::ui::RefreshHint;


constexpr char kTag[] = "pip";
#ifdef PIP_BATTERY_TEST
constexpr uint32_t kBatteryPollMs = 60000;  // the test build walks the battery down, a reading a minute
#endif
#ifndef PIP_BATTERY_TEST
constexpr uint32_t kBatteryPollMs = 60000;
#endif
constexpr uint32_t kInputPollMs = 10;
constexpr uint32_t kTouchPollMs = 20;
constexpr uint32_t kTouchStaleMs = 120;       // no report this long while touching: finger lifted
constexpr uint32_t kTouchStatsLogMs = 15000;  // bring-up diagnostics
constexpr char kPetRecord[] = "pet.json";
constexpr char kFocusRecord[] = "focus.json";
constexpr char kNotesRecord[] = "notes.json";
constexpr uint32_t kNotesSaveQuietMs = 2000;   // notes: save once edits pause...
constexpr uint32_t kNotesSaveMaxMs = 10000;    // ...or after this long at most
constexpr uint32_t kNotesWebWaitMs = 2000;     // the phone page waits this long for the notes
constexpr char kWeatherRecord[] = "weather.json";
constexpr uint32_t kIndoorReadMs = 30000;      // the SHT40, while Environment is open
constexpr char kHistoryRecord[] = "indoor.json";
constexpr char kSudokuRecord[] = "sudoku.json";
constexpr char kSeenRecord[] = "wifi_seen.json";  // the networks Pip has met, as salted hashes
constexpr char kJournalRecord[] = "journal.json";
constexpr char kSocialRecord[] = "social.json";        // Pip's BLE identity (id, appearance seed)
constexpr char kEncountersRecord[] = "encounters.json";  // the Pips met (plan §4.2)
constexpr uint32_t kLookAroundMs = 8000;               // one Nearby "look around" scan window
constexpr uint32_t kSocialPollMs = 500;                // refresh the Nearby view while scanning
constexpr uint32_t kSudokuSaveQuietMs = 2000;  // Sudoku: save once moves pause...
constexpr uint32_t kSudokuSaveMaxMs = 10000;   // ...or after this long at most
constexpr char kLifeRecord[] = "life.json";
constexpr char kVoiceRecord[] = "voice.json";  // the voice notes' settings and monthly count (plan §4.1)
constexpr char kScreenRecord[] = "screen.json";
constexpr uint32_t kLifeSaveQuietMs = 2000;    // the life counter: save once taps pause...
constexpr uint32_t kLifeSaveMaxMs = 10000;     // ...or after this long at most
constexpr uint32_t kHistoryRetryMs = 30000;    // after a failed history reading while awake
// History wakes aim this far into each half hour: the sleep timer runs ~0.2%
// fast (F7), so a wake aimed at the boundary itself could land just before it.
constexpr int64_t kHistoryWakeLateS = 20;
#ifdef PIP_HISTORY_TEST
constexpr int64_t kHistoryTestWakeS = 60;
#endif
#ifdef PIP_PICTURE_TEST
// Every timer wake turns the pictures (with Hourly or Daily chosen), so a
// battery run counts their cost; the last sleep's summary is kept here.
constexpr int64_t kPictureTestWakeS = 120;
constexpr char kPowerRecord[] = "power.txt";
#endif
constexpr uint32_t kSaveQuietMs = 5000;      // save once changes have settled...
constexpr uint32_t kSaveMaxDelayMs = 30000;  // ...but never keep changes unsaved longer than this
constexpr uint32_t kIdleSleepMs = 3 * 60 * 1000;  // no input this long: sleep
// A game's totals stay on screen through quiet stretches of play.
constexpr uint32_t kLifeIdleSleepMs = 30 * 60 * 1000;
// A book's page may take a while to read.
constexpr uint32_t kReaderIdleSleepMs = 10 * 60 * 1000;
constexpr int64_t kClockSyncEveryS = 24 * 3600;    // join Wi-Fi to set the clock at most this often
constexpr uint32_t kNetPollMs = 250;               // status polling while a network job runs
constexpr uint32_t kNetRequestPollMs = 3000;       // ...and for a while after a request
constexpr uint32_t kNetShutdownMs = 3000;

// Chimes for the end of a focus session and of a break (2.4 kHz is the buzzer's demo tone).
constexpr bsp::Tone kWorkDoneChime[] = {{1800, 110}, {0, 70}, {2400, 110}, {0, 70}, {3000, 220}};
constexpr bsp::Tone kBreakDoneChime[] = {{2400, 90}, {0, 110}, {2400, 90}};
// A life total held for ±10: two quick notes, rising or falling.
constexpr bsp::Tone kLifeTenUpBeep[] = {{1800, 60}, {2600, 80}};
constexpr bsp::Tone kLifeTenDownBeep[] = {{2600, 60}, {1800, 80}};
constexpr uint32_t kSleepMagic = 0x50495032;  // "PIP2" (PIP1 had no picture or power)

// The last items a voice note added to a list, so they can be taken back.
// Under BookLock.
struct VoiceAddRecord {
    std::string name;          // the note; "" for none
    uint32_t entry = 0;        // the list
    bool created = false;      // the list was made for them
    uint32_t first_item = 0;   // the items' ids run from here...
    uint32_t end_item = 0;     // ...to just before here
};

// The battery as Pip fell asleep (plan §3.6), kept so quick timer wakes and
// the next full wake know it: a low battery changes no sleep pictures, and a
// nearly empty one arms no timer wakes at all.
enum SleepFlags : uint32_t {
    kSleepBatteryLow = 1,
    kSleepBatteryFlat = 2,
};

// What an armed timer wake does.
enum TimerKind : uint32_t {
    kTimerFull = 0,     // wake properly (a focus session's end, test builds)
    kTimerHistory = 1,  // read the indoor history and sleep again
    kTimerPicture = 2,  // that, and the next sleep picture (plan §4.5)
};

// The sleep picture as Pip fell asleep, for timer wakes that change it
// without the shell or storage, and the picture on the panel now.
struct SleepPicture {
    int64_t shown_at;  // epoch seconds the picture on the panel went up; 0 when unknown
    uint8_t show;      // pip::state::SleepShow
    uint8_t change;    // pip::state::PictureChange
    uint8_t turned;    // the screen turned around
    uint8_t count;     // pictures on the card at the last look (at most 255)
    uint8_t outfit;    // pip::pet::Outfit Pip fell asleep in, for the badge (plan §3.11)
    char file[67];     // the picture on the panel; "" for none (names are at most 64)
    char since[16];    // "Asleep since" as first drawn
};
static_assert(sizeof(SleepPicture) == 96, "SleepPicture has padding");

// What the battery spent while Pip slept: logged at the next full wake.
struct SleepPower {
    int64_t slept_at;        // epoch seconds Pip fell asleep; 0 when unknown
    int32_t remaining;       // the gauge's remaining capacity then (0.1 mAh); -1 when unknown
    uint16_t history_wakes;  // quick wakes since
    uint16_t picture_wakes;
};
static_assert(sizeof(SleepPower) == 16, "SleepPower has padding");

// Kept in RTC memory through deep sleep. Any other reset reloads it from the
// image, so the magic and checksum say whether it survived. Fixed-size fields
// only, with no padding, so the checksum covers exactly the data.
struct SleepState {
    uint32_t magic;
    uint32_t check;
    uint32_t timer_kind;  // TimerKind: what the armed timer wake does
    uint32_t flags;       // SleepFlags: the battery as Pip fell asleep (0 in images before 2026-11-17)
    int64_t focus_due;    // epoch seconds when a running session or break ends; 0 when none
    SleepPicture picture;
    SleepPower power;
    pip::env::History history;
};
static_assert(sizeof(SleepState) == 24 + sizeof(SleepPicture) + sizeof(SleepPower) + sizeof(pip::env::History),
              "SleepState has padding");

// Shared state, defined in app_state.cpp.
extern QueueHandle_t s_events;
extern uint8_t *s_frame;
extern pip::state::PetState s_pet;
extern pip::focus::Timer s_timer;
extern uint32_t s_focus_seq;
extern bool s_wall_valid;
extern int64_t s_wall_offset;
extern bool s_clock_pending;
extern int64_t s_pending_offset;
extern pip::notes::Book s_book;
extern SemaphoreHandle_t s_book_lock;
extern std::atomic<bool> s_notes_edited_on_web;
extern bool s_notes_unsaved;
extern pip::sudoku::Game s_sudoku;
extern bool s_sudoku_unsaved;
extern pip::state::LifeGame s_life;
extern bool s_life_unsaved;
extern pip::voice::VoiceSettings s_voice_settings;
extern std::atomic<uint32_t> s_voice_usage_pending;
extern pip::net::Seen s_seen;
extern bool s_seen_unsaved;
extern bool s_listen_session;
extern uint32_t s_survey_revision;
extern pip::state::Journal s_journal;
extern bool s_journal_ok;
extern pip::social::Encounters s_encounters;
extern uint64_t s_social_id;
extern uint16_t s_social_seed;
extern bool s_social_started;
extern bool s_scan_active;
extern bool s_greet_started;
extern bool s_card;
extern SemaphoreHandle_t s_voice_lock;
extern std::string s_recording_name;
extern std::string s_claimed_name;
extern int s_battery_percent;
extern pip::state::BatteryLevel s_power;
extern pip::state::BatteryReading s_battery;
extern VoiceAddRecord s_last_add;
extern uint32_t s_unnamed;
extern std::atomic<bool> s_voice_changed;
extern pip::backup::Bundle s_restore;
extern std::atomic<bool> s_restore_ready;
extern SleepState s_sleep;
extern bool s_history_unsaved;
#ifdef PIP_DISCHARGE_TEST
extern int s_pet_copy;
extern uint32_t s_pet_loaded_seq;
#endif

struct VoiceLock {
    VoiceLock() { xSemaphoreTake(s_voice_lock, portMAX_DELAY); }
    ~VoiceLock() { xSemaphoreGive(s_voice_lock); }
};

struct BookLock {
    bool held;
    explicit BookLock(TickType_t wait = portMAX_DELAY) : held(xSemaphoreTake(s_book_lock, wait) == pdTRUE) {}
    ~BookLock()
    {
        if (held) {
            xSemaphoreGive(s_book_lock);
        }
    }
};

// app_state.cpp
uint32_t now_ms();
int64_t wall_now();
void read_wall_clock();
void adopt_wall_clock(pip::ui::Shell &shell, int64_t offset);
void take_synced_clock(pip::ui::Shell &shell);

// records.cpp
bool save_notes(const char *reason);
void load_notes();
bool save_sudoku(const char *reason);
bool save_life(const char *reason);
void load_screen(pip::ui::Shell &shell);
void save_screen(pip::ui::Shell &shell);
void load_life();
void load_sudoku();
void save_journal();
void load_journal();
void save_shell_events(pip::ui::Shell &shell);
void add_event(pip::ui::Shell &shell, const pip::state::Event &event);
bool save_focus();
void load_focus();
bool save_pet(const char *reason);
void load_pet();
// Plays an occasion's tune on the buzzer (plan §3.11), in patterns of up to 8 notes.
void play_holiday_tune(pip::pet::Occasion occasion);

// environment.cpp
pip::env::Weather load_weather();
void take_fetched_weather(pip::ui::Shell &shell, bool storage_ok);
bool save_history();
void load_history();
pip::env::Indoor read_indoor();
void take_indoor(pip::ui::Shell &shell);

// sleep.cpp
pip::state::BatteryLevel level_from_flags(uint32_t flags);
uint32_t flags_for(pip::state::BatteryLevel level);
uint32_t sleep_check();
bool sleep_state_kept();
const char *timer_kind_name(uint32_t kind);
bool picture_turn_due(int64_t at);
uint32_t arm_wake(int64_t now, int64_t focus_due, uint32_t min_timer_s);
void history_wake();
void log_sleep_power(bool storage_ok);
void picture_wake();
void show_updating(const char *version);
[[noreturn]] void go_to_sleep(pip::ui::Shell &shell, Canvas &canvas, bool storage_ok, const char *why, uint32_t min_timer_s = 0);
void show_message(pip::ui::Shell &shell, Canvas &canvas, pip::ui::Expression face, const char *title, const char *body);
[[noreturn]] void restore_backup(pip::ui::Shell &shell, Canvas &canvas, bool storage_ok);
[[noreturn]] void restart_into_update(pip::ui::Shell &shell, Canvas &canvas, bool storage_ok);

// battery.cpp
pip::state::BatteryReading read_battery();
int read_battery_percent();
void stop_radio_for_battery();
void apply_battery(pip::ui::Shell &shell, const pip::state::BatteryReading &reading);
void update_about(pip::ui::Shell &shell);

// social.cpp
std::string social_to_json();
void new_identity();
void save_social();
void load_social();
void load_encounters();
void save_encounters();
uint8_t social_mood();
bool ensure_social();
void collect_sightings(pip::ui::Shell &shell);
void collect_greetings(pip::ui::Shell &shell);
void collect_pwn_sightings(pip::ui::Shell &shell);

// wifi.cpp
void load_seen();
void take_survey(pip::ui::Shell &shell, bool storage_ok);
void collect_listen_networks(pip::ui::Shell &shell);
void finish_listen_networks(pip::ui::Shell &shell, bool storage_ok);
bool is_capture_name(const std::string &name);
int64_t capture_epoch(const std::string &name);
std::string web_captures_list();
std::string web_capture_path(const std::string &name);
bool web_capture_delete(const std::string &name);

// voice_notes.cpp
void load_voice_settings();
void save_voice_settings();
bool ensure_card();
std::string voice_path(const std::string &name);
bool read_transcript(const std::string &name, pip::voice::Transcript &out);
bool write_transcript(const std::string &name, const pip::voice::Transcript &transcript);
std::vector<pip::voice::Note> list_voice_notes();
void refresh_voice(pip::ui::Shell &shell);
void repair_voice_notes();
void start_voice(pip::ui::Shell &shell);
void stop_voice(pip::ui::Shell &shell);
bool delete_voice(const std::string &name);
void expire_voice_notes(pip::ui::Shell &shell);
bool voice_to_note(const std::string &name);
bool same_title(const std::string &a, const std::string &b);
bool voice_add_items(const std::string &name, const std::string &title, const std::vector<std::string> &items, std::string &line);
bool undo_voice_add(const std::string &name, std::string &line);
bool web_voice_add(const std::string &name, const std::string &list, const std::vector<std::string> &items, std::string &problem);
void request_transcription();
std::vector<std::string> net_voice_waiting();
std::string net_voice_claim(const std::string &name);
void net_voice_done(const std::string &name, bool ok, const std::string &text);
std::string web_voice_list();
std::string web_voice_path(const std::string &name);
bool web_voice_delete(const std::string &name);

// web.cpp
std::string web_read_notes();
bool web_edit_notes(const std::string &json, std::string &notes);
std::string web_backup();
bool web_restore(const std::string &json, std::string &problem);

// input.cpp
void input_task(void *has_touch_arg);

// test_builds.cpp
#ifdef PIP_HOP_TEST
void hop_test_tick(const pip::net::Status &status);
#endif
#ifdef PIP_STORAGE_STRESS
[[noreturn]] void storage_stress();
#endif
#ifdef PIP_DISCHARGE_TEST
void test_screen(const char *title, const char *body);
void discharge_append(const char *line);
int discharge_print();
[[noreturn]] void discharge_test(bool boot_saved);
#endif

}  // namespace app
