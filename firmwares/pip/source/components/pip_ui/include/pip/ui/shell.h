#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "pip/focus/timer.h"
#include "pip/gfx/canvas.h"
#include "pip/gfx/frame.h"
#include "pip/input/event.h"
#include "pip/pet/engine.h"
#include "pip/pet/outfit.h"
#include "pip/env/history.h"
#include "pip/env/weather.h"
#include "pip/social/encounters.h"
#include "pip/state/battery.h"
#include "pip/state/screen.h"
#include "pip/state/zone.h"
#include "pip/ui/chrome.h"
#include "pip/ui/hit.h"
#include "pip/ui/env_screen.h"
#include "pip/ui/home_screen.h"
#include "pip/ui/images_screen.h"
#include "pip/ui/journal_screen.h"
#include "pip/ui/life_screen.h"
#include "pip/ui/nearby_screen.h"
#include "pip/ui/notes_screen.h"
#include "pip/ui/reader_screen.h"
#include "pip/ui/refresh.h"
#include "pip/ui/screens.h"
#include "pip/ui/settings.h"
#include "pip/ui/sudoku_screen.h"
#include "pip/ui/voice_screen.h"
#include "pip/ui/wifi_screen.h"

namespace pip::ui {

// How a whole picture of that shape lies on the panel: the way Pip is held
// when it matches, else turned to fit; `turned` is the screen setting's
// "turned around". A picture lies the way it was made, however Pip is held.
gfx::Turn picture_turn(bool portrait_picture, bool turned);

// The app shell: four tabs, tools inside the Tools tab, a focus ring for
// button users, hit-tested taps, and Pip's reactions and idle blink. Time is
// passed in (milliseconds since boot), so the same code runs on the device and
// in host tests. Wall-clock seconds, which the pet engine and focus timer use,
// are now_ms / 1000 + the offset from set_wall_clock().
//
// Button map (the plan's §3.4 proposal):
//   Up/Down click: move focus     OK click: activate focus
//   Up long: back                 OK long (2 s): sleep (see take_sleep_request)
//   Down hold: push-to-talk placeholder
class Shell {
public:
    static constexpr uint32_t kBlinkIntervalMs = 20000;
    static constexpr uint32_t kBlinkLengthMs = 300;
    static constexpr uint32_t kRewardMs = 8000;

    enum class Tool : uint8_t { None, Focus, Notes, Environment, Sudoku, Wifi, Voice, Life, Reader, Images, Nearby, Journal };
    // LifeTenUp/LifeTenDown: a held life total changed by 10, said at once
    // since the screen takes a second to show it.
    enum class Chime : uint8_t { None, WorkDone, BreakDone, Holiday, LifeTenUp, LifeTenDown };
    // The Nearby tool's requests to the social (BLE) service: toggle Pip's
    // opt-in advertising (discoverable_wanted()), run a look-around scan, or
    // give Pip a new identity.
    enum class SocialRequest : uint8_t { None, SetDiscoverable, LookAround, ResetIdentity };
    enum class NetRequest : uint8_t {
        None, StartSetup, StopSetup, SyncClock, Forget, ForgetNetwork, OpenPortal, ClosePortal, Survey, Check, Listen,
        StopListen, StartCapture, StopCapture
    };

    Shell(pet::Engine &engine, focus::Timer &timer);

    void set_battery(int percent);
    // The battery's level (pip/state/battery.h, plan §3.6). When it turns low,
    // Pip says once that the radio stays off until it's charged; while it's
    // low the status strip says "Low battery". At Critical the sleep screen
    // asks to be charged instead of showing a picture or a book.
    void set_power(state::BatteryLevel level, uint32_t now_ms);
    state::BatteryLevel power() const { return power_; }
    // Radio work the screen asked for was refused for a low battery: the
    // status strip says "Charge me first" for kRefusedMs.
    static constexpr uint32_t kRefusedMs = 4000;
    void radio_refused(uint32_t now_ms);
    // The status strip as last drawn (for tests).
    const StatusModel &status() const { return status_; }
    void set_wall_clock(int64_t offset_s, bool valid);
    // The network service's latest status; redraws when its revision changes.
    void set_net(const NetView &net);
    // Makes the Notes tool available, showing and editing `book`.
    void attach_notes(notes::Book &book);
    // The book changed elsewhere (the phone page).
    void notes_updated();
    // True once after the device changed the book (the caller saves it).
    bool take_notes_changed();
    // The Environment tool's readings; the caller reads the sensor while it's open.
    void set_indoor(const env::Indoor &indoor);
    void set_weather(const env::Weather &weather);
    bool environment_open() const { return tab_ == Tab::Tools && tool_ == Tool::Environment; }
    bool journal_open() const { return tab_ == Tab::Tools && tool_ == Tool::Journal; }
    // The indoor history Environment charts; the caller records into it and
    // calls history_updated() after each new reading.
    void attach_history(const env::History &history);
    void history_updated();
    // Voice notes (plan §4.1): holding Down or tapping Quick note asks the
    // caller to start recording, letting go or tapping Stop to stop. A note
    // being read can be saved into Notes; Send now asks for the waiting ones
    // to go to the transcription service.
    // A note that asks for items on a list gets a card to tick them, choose
    // the list and add them (AddItems, then UndoAdd to take them back).
    enum class VoiceRequest : uint8_t { None, Start, Stop, Delete, SaveAsNote, Transcribe, AddItems, UndoAdd };
    VoiceRequest take_voice_request();
    const std::string &voice_to_delete() const { return voice_delete_; }
    const std::string &voice_selected() const { return voice_open_; }  // the note being read
    // The caller saved (or couldn't save) the note being read into Notes.
    void voice_noted(bool ok, uint32_t now_ms);
    // What AddItems asks for: the note, the list (by title; a new one when
    // new_list) and the ticked items.
    struct VoiceAdd {
        std::string name;
        std::string list;
        bool new_list = false;
        std::vector<std::string> items;
    };
    const VoiceAdd &voice_add() const { return voice_add_; }
    // The caller added the items (or took them back, or couldn't): Pip says
    // `line`, and Undo shows while `can_undo`.
    void voice_added(bool ok, const char *line, bool can_undo, uint32_t now_ms);
    void voice_started(uint32_t now_ms);
    // Recording ended; Pip says `line` (saved, too short, no card...).
    void voice_stopped(bool saved, const char *line, uint32_t now_ms);
    void set_voice_notes(std::vector<voice::Note> notes, bool card);
    // The voice notes' settings and this month's count (pip/voice/voice.h),
    // for Settings' Voice notes page. The page changes keep_days; the caller
    // saves when take_voice_settings_changed() says so.
    void set_voice_settings(const voice::VoiceSettings &settings);
    const voice::VoiceSettings &voice_settings() const { return voice_settings_; }
    bool take_voice_settings_changed();
    // The local month (year * 100 + month) at `now_ms`, for counting minutes
    // transcribed; 0 when the clock is unknown.
    int month_at(uint32_t now_ms) const;
    // Around a holiday, Pip's hatch day or the user's birthday (plan §3.11):
    // the occasion for the local date at `now_ms`. None with the clock
    // unknown or outfits turned off. `the_day`, when given, says whether it
    // is the day itself (Pip says something) rather than a day around it.
    pet::Occasion occasion(uint32_t now_ms, bool *the_day = nullptr) const;
    bool recording() const { return recording_; }
    // A finished scan for the Wi-Fi tool: which networks are new to Pip, and
    // when it ran (epoch seconds). New ones make Pip curious.
    void set_survey(const net::Survey &survey, const bool *is_new, int new_count, int64_t at, uint32_t now_ms);
    // New networks Pip met: the same counter, reaction and Journal event as a
    // survey's new networks.
    void networks_met(int new_count, int64_t at, uint32_t now_ms);
    // New networks heard while listening (plan §4.3). They're added up over the
    // session and counted once it ends, with listen_finished(): one Journal
    // event and one reaction a session, not one for each network as the
    // channel hopping turns them up.
    void networks_heard(int new_count);
    // The listening session ended: what it heard counts now, through
    // networks_met(). Returns how many networks counted.
    int listen_finished(int64_t at, uint32_t now_ms);
    void set_diagnosis(const net::Diagnosis &diagnosis);
    // The listening session as it stands. A burst of deauth or disassoc
    // frames makes Pip react. While the Listen view is open it redraws at
    // once for something new, otherwise at most every kListenRedrawMs.
    static constexpr uint32_t kListenRedrawMs = 10000;
    void set_listening(const net::Listening &listening, uint32_t now_ms);
    // The channel a Listen request stays on (0: hop).
    int listen_channel() const { return listen_channel_; }
    // What a StartCapture request wants: the filter, and the notable row for a
    // one-network capture (-1 otherwise).
    net::CaptureFilter capture_filter() const { return capture_req_filter_; }
    int capture_index() const { return capture_req_index_; }
    bool wifi_open() const { return tab_ == Tab::Tools && tool_ == Tool::Wifi; }
    // The network a ForgetNetwork request is for.
    int forget_slot() const { return forget_slot_; }
    // The Journal's timeline. Events happen here (focus, Sudoku, networks) and
    // in the caller (voice notes); the caller keeps the journal and saves it.
    void attach_journal(const state::Journal &journal);
    // Events since the last call, for the caller to add and save.
    bool take_events(std::vector<state::Event> &out);
    void journal_updated();
    // Makes the Sudoku tool available, playing `game`.
    void attach_sudoku(sudoku::Game &game);
    // Makes the life counter available, keeping `game`.
    void attach_life(state::LifeGame &game);
    // True once after a life total or the game changed (the caller saves it).
    bool take_life_changed();
    // The life counter is on screen: the caller lets Pip stay awake longer.
    bool life_open() const { return tab_ == Tab::Tools && tool_ == Tool::Life; }
    // True once after a Sudoku move (the caller saves the game).
    bool take_sudoku_changed();
    // Makes the Reader tool available. The caller does its slow work (the
    // card, preparing books) on take_reader_request(), through reader(), and
    // then calls reader_updated().
    void attach_reader();
    ReaderScreen *reader() { return reader_ ? &*reader_ : nullptr; }
    ReaderScreen::Request take_reader_request();
    void reader_updated(RefreshHint hint = RefreshHint::Page);
    bool reader_open() const { return tab_ == Tab::Tools && tool_ == Tool::Reader; }
    // A book's page is on screen: the caller lets Pip stay awake longer.
    bool reading() const { return reader_open() && reader_->on_page(); }
    // Makes the Images tool available (plan §4.5). The caller looks at the
    // card and loads pictures on take_images_request(), through images(),
    // then calls images_updated().
    void attach_images();
    ImagesScreen *images() { return images_ ? &*images_ : nullptr; }
    ImagesScreen::Request take_images_request();
    void images_updated(RefreshHint hint = RefreshHint::Page);
    bool images_open() const { return tab_ == Tab::Tools && tool_ == Tool::Images; }
    // Makes the Nearby tool available (plan §4.2, Stage 1). `met` is the
    // encounter journal; the caller runs the BLE service, refreshes the live
    // state with set_social() each loop and acts on take_social_request().
    void attach_social(const social::Encounters &met);
    void set_social(uint64_t pip_id, bool discoverable, bool scanning, uint32_t heard);
    // What the Nearby tool asks the social service to do, once per request.
    SocialRequest take_social_request();
    // The opt-in advertising state the user has toggled (what SetDiscoverable wants).
    bool discoverable_wanted() const { return discoverable_wanted_; }
    bool nearby_open() const { return tab_ == Tab::Tools && tool_ == Tool::Nearby; }
    // The sleep screen's choice, from the phone page (saved like the rest
    // of screen.json).
    void set_sleep_choice(state::SleepShow show, const std::string &picture);
    // The sleep picture's pixels, loaded by the caller just before
    // render_sleep(); nullptr (or a failed load) means snoozing Pip.
    void set_sleep_picture(const uint8_t *pixels, const gfx::PictureInfo &info);
    // The book for a Book sleep screen (its strings and cover kept by the
    // caller until render_sleep()); nullptr when there's none to show, which
    // means snoozing Pip.
    void set_sleep_book(const BookSleep *book);

    // How Pip is held (plan §3.16), from screen.json; Settings changes it.
    void set_screen(const state::ScreenPrefs &prefs);
    const state::ScreenPrefs &screen() const { return screen_; }
    // True once after Settings changed it (the caller saves it).
    bool take_screen_changed();
    // How the next frame lies on the panel: portrait when Pip is held upright
    // and the screen has a portrait layout, landscape otherwise.
    gfx::Turn frame_turn() const;

    // Apply one input event (touch in landscape screen coordinates, as the
    // input task maps it). Returns true when the screen needs redrawing.
    bool handle(const input::Event &event, uint32_t now_ms);

    // Advance reactions, the idle blink and the focus timer. Returns true
    // when the screen needs redrawing.
    bool tick(uint32_t now_ms);

    // Milliseconds from now_ms until tick() has work to do.
    uint32_t ms_until_next_tick(uint32_t now_ms) const;

    // Draws the current screen and records its targets; clears the pending
    // hint. The canvas takes the frame's shape (480×800 for portrait); the
    // result is how to show it (display_submit()'s turn).
    gfx::Turn render(gfx::Canvas &canvas);

    RefreshHint pending_hint() const { return hint_; }
    Tab tab() const { return tab_; }
    Tool tool() const { return tool_; }
    // Which Settings page shows (its list, or a section's page).
    SettingsPage settings_page() const { return settings_page_; }
    // What Settings' About page shows that only the device knows.
    void set_about(const AboutInfo &about);
    int focused_target() const { return focus_id_; }
    const HitList &targets() const { return targets_; }
    Expression face() const;
    const char *speech() const;

    // True once after the focus timer's durable state changed (the caller saves it).
    bool take_focus_changed();
    // The chime to play, once per finished session; Holiday plays
    // tune_occasion()'s tune, once on the day itself.
    Chime take_chime();
    pet::Occasion tune_occasion() const { return tune_occasion_; }
    // True once after the user asked to sleep (Up and Down held together).
    bool take_sleep_request();
    // What the user asked the network service to do, once per request.
    NetRequest take_net_request();
    // Draws the image left on the panel during deep sleep.
    gfx::Turn render_sleep(gfx::Canvas &canvas, uint32_t now_ms);
    // After render_sleep(): when Pip fell asleep, as drawn ("9:14 pm"; ""
    // without a clock), for a timer wake that draws the sleep screen again.
    const char *asleep_since() const { return since_; }
    // What Pip wore on the last sleep screen (plan §3.11), for timer wakes
    // that redraw its corner of a sleep picture.
    pet::Outfit asleep_outfit() const { return sleep_outfit_; }
    // A whole-screen message from Pip, held the way Pip is held.
    gfx::Turn render_message(gfx::Canvas &canvas, Expression face, const char *title, const char *body);

private:
    int64_t wall(uint32_t now_ms) const { return wall_valid_ ? wall_offset_ + now_ms / 1000 : now_ms / 1000; }
    void mark(RefreshHint hint);
    void draw_screen(gfx::Canvas &canvas);
    // Whether the current screen has a portrait layout yet.
    bool portrait_ready() const;
    // The turn for screens that always have a portrait layout.
    gfx::Turn held_turn() const;
    // The turn for a whole picture of that shape (see ui::picture_turn()).
    gfx::Turn picture_turn(bool portrait_picture) const;
    void open_images();
    void select_tab(Tab tab);
    void open_focus();
    void open_notes();
    void open_environment(uint32_t now_ms);
    void open_sudoku(uint32_t now_ms);
    void open_life(uint32_t now_ms);
    void open_reader();
    void open_wifi();
    void open_nearby();
    void open_voice();
    void plan_voice();  // works out the open note's card
    void leave_tool();
    void draw_focus(gfx::Canvas &canvas);  // the ring around the focused target, for button users
    PortalView portal_view() const;
    // Settings' Phone page, from anywhere (the library's Add books, the status
    // pill, the Clock page's time zone): Back returns where it came from.
    // `start` asks for the page when it can start now.
    void open_phone_page(bool start);
    void open_settings_page(SettingsPage page);
    // The status strip's title on a Settings page: where Back goes.
    const char *phone_back_label() const;
    // Local time: the phone page's zone, else the weather place's offset, else UTC.
    state::Zone local_zone() const;
    void describe_zone(char *out, size_t size) const;
    void back();
    void move_focus(int step);
    void activate(int target_id, uint32_t now_ms);
    void react(const pet::Reaction &reaction, uint32_t now_ms, uint32_t duration_ms);
    void end_reaction();
    void focus_job_label(uint32_t now_ms, char *out, size_t size) const;
    // Whether the idle blink may run now. tick() and ms_until_next_tick() must
    // agree on this, or the deadline goes stale and the main loop spins.
    bool can_blink() const;

    pet::Engine &engine_;
    focus::Timer &timer_;
    int64_t wall_offset_ = 0;
    bool wall_valid_ = false;

    HitList targets_;
    state::ScreenPrefs screen_;
    bool screen_changed_ = false;
    SettingsPage settings_page_ = SettingsPage::List;
    // Where the Phone page was opened from, for Back (when it wasn't the list).
    struct PhoneReturn {
        bool set = false;
        Tab tab = Tab::Settings;
        Tool tool = Tool::None;
        SettingsPage page = SettingsPage::List;
    };
    PhoneReturn phone_return_;
    AboutInfo about_;
    voice::VoiceSettings voice_settings_;
    bool voice_settings_changed_ = false;
    gfx::Turn last_turn_ = gfx::Turn::Landscape;  // how the last frame drawn lies: touches map through it
    StatusModel status_;
    Tab tab_ = Tab::Companion;
    Tool tool_ = Tool::None;
    int focus_id_ = -1;
    RefreshHint hint_ = RefreshHint::Page;
    uint32_t last_tick_ms_ = 0;
    state::BatteryLevel power_ = state::BatteryLevel::Unknown;
    bool refused_ = false;         // "Charge me first" is in the status strip
    uint32_t refused_until_ = 0;

    bool reacting_ = false;
    bool listening_ = false;
    pet::Reaction reaction_;
    uint32_t reaction_until_ = 0;
    bool blinking_ = false;
    uint32_t next_blink_at_ = kBlinkIntervalMs;

    uint32_t shown_minutes_ = 0;
    bool focus_changed_ = false;
    Chime chime_ = Chime::None;
    bool sleep_requested_ = false;

    NetView net_;
    NetRequest net_request_ = NetRequest::None;
    int confirm_forget_ = -1;     // a slot, net::kMaxNetworks for all, -1 for none
    int forget_slot_ = -1;
    bool starting_setup_ = false;
    bool portal_requested_ = false;

    std::optional<NotesScreen> notes_;
    std::optional<SudokuScreen> sudoku_;
    std::optional<LifeScreen> life_;
    std::optional<ReaderScreen> reader_;
    std::optional<ImagesScreen> images_;
    const uint8_t *sleep_pixels_ = nullptr;
    gfx::PictureInfo sleep_info_;
    std::optional<BookSleep> sleep_book_;
    net::Survey survey_;
    bool survey_new_[net::kSurveyMax] = {};
    int survey_new_count_ = 0;
    int64_t surveyed_at_ = 0;
    net::Diagnosis diagnosis_;
    bool wifi_connection_ = false;  // the check view, rather than nearby
    bool wifi_listen_ = false;      // the listening view, rather than either
    net::Listening heard_;  // the listening session (listening_ is Pip hearing a voice note)
    uint32_t heard_drawn_at_ = 0;
    int listen_channel_ = 0;
    int listen_new_ = 0;  // networks new to Pip heard this listening session, not yet counted
    net::CaptureFilter capture_filter_ = net::CaptureFilter::All;      // the chip's choice (all / management)
    net::CaptureFilter capture_req_filter_ = net::CaptureFilter::All;  // what StartCapture asks for
    int capture_req_index_ = -1;                                      // the notable row for OneNetwork
    int wifi_page_ = 0;
    const state::Journal *journal_ = nullptr;
    std::vector<state::Event> events_;
    int journal_page_ = 0;
    // Nearby tool (plan §4.2, Stage 1). The encounter journal is the caller's;
    // the rest is the live BLE state it feeds in through set_social().
    const social::Encounters *encounters_ = nullptr;
    uint64_t social_id_ = 0;
    bool social_discoverable_ = false;
    bool social_scanning_ = false;
    uint32_t social_heard_ = 0;
    bool discoverable_wanted_ = false;
    bool social_confirm_reset_ = false;
    SocialRequest social_request_ = SocialRequest::None;
    std::vector<voice::Note> voice_notes_;
    bool voice_card_ = true;
    bool recording_ = false;
    bool hold_to_talk_ = false;  // Down is held: letting go stops
    VoiceRequest voice_request_ = VoiceRequest::None;
    std::string voice_delete_;
    int voice_page_ = 0;
    int voice_rows_ = kVoiceRowsPerPage;  // notes a page, as last drawn
    int voice_confirm_ = -1;
    std::string voice_open_;  // the note being read; "" for the list
    // The open note's card: what it asks for, ticks, the lists to choose from
    // (the suggested one first), and the note and text it was worked out for.
    voice::Suggestion voice_suggestion_;
    std::vector<bool> voice_chosen_;
    std::vector<std::pair<std::string, bool>> voice_lists_;  // title, new
    size_t voice_list_at_ = 0;
    std::string voice_planned_;
    VoiceAdd voice_add_;
    std::string voice_undo_;  // the note whose items were just added
    const notes::Book *book_ = nullptr;
    env::Indoor indoor_;
    env::Weather weather_;
    const env::History *history_ = nullptr;
    bool env_history_ = false;  // Environment shows the past day
    state::Zone phone_zone_;
    bool has_phone_zone_ = false;
    char zone_text_[64] = {};
    char zone_short_[64] = {};
    char since_[16] = {};
    pet::Outfit sleep_outfit_ = pet::Outfit::None;
    pet::Occasion tune_occasion_ = pet::Occasion::None;
    // The occasion today, how many days past its day, and the local day as yyyymmdd.
    pet::Occasion occasion_today(uint32_t now_ms, int *days, uint32_t *day_key) const;

    char headline_[48] = {};
    mutable char chatter_[64] = {};  // speech() around an occasion
    char job_[24] = {};
};

}  // namespace pip::ui
