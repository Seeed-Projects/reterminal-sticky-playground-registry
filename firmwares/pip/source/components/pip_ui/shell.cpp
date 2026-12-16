#include "pip/ui/shell.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "pip/ui/screens.h"

namespace pip::ui {
namespace {

using input::Button;
using input::Kind;

constexpr uint32_t kNoDeadlineMs = 60000;

void shape(gfx::Canvas &canvas, gfx::Turn turn)
{
    const bool portrait = gfx::is_portrait(turn);
    canvas.set_shape(portrait ? gfx::kScreenHeight : gfx::kScreenWidth,
                     portrait ? gfx::kScreenWidth : gfx::kScreenHeight);
}

// A touch event in the coordinates of a frame shown with `turn`: its point
// mapped, and a swipe named for the way it went across the frame.
input::Event in_frame(const input::Event &event, gfx::Turn turn)
{
    if (turn == gfx::Turn::Landscape || !input::is_touch(event.kind)) {
        return event;
    }
    input::Event out = event;
    const gfx::Point at = gfx::frame_point(turn, event.x, event.y);
    out.x = at.x;
    out.y = at.y;
    // Landscape's left, right, up and down, as they run across the frame.
    static constexpr Kind kFlipped[] = {Kind::SwipeRight, Kind::SwipeLeft, Kind::SwipeDown, Kind::SwipeUp};
    static constexpr Kind kClockwise[] = {Kind::SwipeUp, Kind::SwipeDown, Kind::SwipeRight, Kind::SwipeLeft};
    static constexpr Kind kCounter[] = {Kind::SwipeDown, Kind::SwipeUp, Kind::SwipeLeft, Kind::SwipeRight};
    const Kind *map = turn == gfx::Turn::LandscapeFlipped    ? kFlipped
                      : turn == gfx::Turn::PortraitClockwise ? kClockwise
                                                             : kCounter;
    switch (event.kind) {
    case Kind::SwipeLeft:
        out.kind = map[0];
        break;
    case Kind::SwipeRight:
        out.kind = map[1];
        break;
    case Kind::SwipeUp:
        out.kind = map[2];
        break;
    case Kind::SwipeDown:
        out.kind = map[3];
        break;
    default:
        break;
    }
    return out;
}

}  // namespace

Shell::Shell(pet::Engine &engine, focus::Timer &timer) : engine_(engine), timer_(timer) {}

void Shell::mark(RefreshHint hint)
{
    hint_ = std::max(hint_, hint);
}

void Shell::set_battery(int percent)
{
    if (percent != status_.battery_percent) {
        status_.battery_percent = percent;
        mark(RefreshHint::Small);
    }
}

void Shell::set_power(state::BatteryLevel level, uint32_t now_ms)
{
    if (level == power_) {
        return;
    }
    const bool was_allowed = state::radio_allowed(power_);
    power_ = level;
    if (was_allowed && !state::radio_allowed(level)) {
        react({Expression::Sleepy, "My battery's low, so I'll keep the radio off."}, now_ms, 8000);
    }
    mark(RefreshHint::Small);  // the status strip's "Low battery"
}

void Shell::set_voice_settings(const voice::VoiceSettings &settings)
{
    voice_settings_ = settings;
    if (tab_ == Tab::Settings && settings_page_ == SettingsPage::Voice) {
        mark(RefreshHint::Small);
    }
}

void Shell::set_about(const AboutInfo &about)
{
    const bool changed = about.millivolts != about_.millivolts || about.usb != about_.usb ||
                         about.card != about_.card || std::strcmp(about.firmware, about_.firmware) != 0;
    about_ = about;
    if (changed && tab_ == Tab::Settings &&
        (settings_page_ == SettingsPage::About || settings_page_ == SettingsPage::List)) {
        mark(RefreshHint::Small);
    }
}

bool Shell::take_voice_settings_changed()
{
    const bool changed = voice_settings_changed_;
    voice_settings_changed_ = false;
    return changed;
}

int Shell::month_at(uint32_t now_ms) const
{
    if (!wall_valid_) {
        return 0;
    }
    const state::CivilTime local = state::to_local(local_zone(), wall(now_ms));
    return local.year * 100 + local.month;
}

pet::Occasion Shell::occasion(uint32_t now_ms, bool *the_day) const
{
    int days = 0;
    const pet::Occasion found = occasion_today(now_ms, &days, nullptr);
    if (the_day != nullptr) {
        *the_day = found != pet::Occasion::None && days == 0;
    }
    return found;
}

pet::Occasion Shell::occasion_today(uint32_t now_ms, int *days, uint32_t *day_key) const
{
    *days = 0;
    if (day_key != nullptr) {
        *day_key = 0;
    }
    if (!wall_valid_ || !screen_.outfits) {
        return pet::Occasion::None;
    }
    const state::Zone zone = local_zone();
    const state::CivilTime today = state::to_local(zone, wall(now_ms));
    pet::MonthDay hatch;
    if (engine_.state().hatched_at > 0) {
        const state::CivilTime hatched = state::to_local(zone, engine_.state().hatched_at);
        hatch = {hatched.month, hatched.day};
    }
    const pet::MonthDay birthday = {net_.birthday_month, net_.birthday_day};
    const pet::Occasion found = pet::occasion_on(today.year, today.month, today.day, hatch, birthday);
    *days = pet::days_from(found, today.year, today.month, today.day, hatch, birthday);
    if (day_key != nullptr) {
        *day_key = static_cast<uint32_t>(today.year * 10000 + today.month * 100 + today.day);
    }
    return found;
}

void Shell::radio_refused(uint32_t now_ms)
{
    refused_ = true;
    portal_requested_ = false;  // a refused phone page isn't joining
    refused_until_ = now_ms + kRefusedMs;
    mark(RefreshHint::Small);
}

void Shell::set_wall_clock(int64_t offset_s, bool valid)
{
    if (valid != wall_valid_ && tab_ == Tab::Settings) {
        mark(RefreshHint::Small);
    }
    wall_offset_ = offset_s;
    wall_valid_ = valid;
}

void Shell::set_net(const NetView &net)
{
    if (net.revision == net_.revision) {
        return;
    }
    const bool activity_changed = net.activity != net_.activity;
    if (net.update_percent != net_.update_percent) {
        // A firmware upload takes over the screen, then shows its progress.
        mark(net_.update_percent < 0 || net.update_percent < 0 ? RefreshHint::Page : RefreshHint::Small);
    }
    if (net.activity == NetActivity::Portal || std::strcmp(net.portal_line, net_.portal_line) != 0) {
        portal_requested_ = false;  // under way, or answered (e.g. no Wi-Fi saved)
    }
    net_ = net;
    has_phone_zone_ = net_.zone_rule[0] != '\0' && state::parse_zone(net_.zone_rule, phone_zone_);
    if (net_.activity != NetActivity::Off) {
        starting_setup_ = false;
    }
    if (tool_ == Tool::Notes || tool_ == Tool::Voice || environment_open() || wifi_open() ||
        (images_open() && !images_->full_screen())) {
        mark(RefreshHint::Small);  // the phone page's banner, notes being sent, the weather's state, a scan or check
    } else if (tab_ == Tab::Settings) {
        mark(activity_changed ? RefreshHint::Page : RefreshHint::Small);
    } else if (activity_changed) {
        mark(RefreshHint::Small);  // the status pill
    }
}

Expression Shell::face() const
{
    if (reacting_) {
        return reaction_.face;
    }
    if (blinking_) {
        return Expression::Blink;
    }
    if (timer_.phase() == focus::Phase::Work && !timer_.paused()) {
        return Expression::Focused;
    }
    return engine_.resting_expression();
}

const char *Shell::speech() const
{
    if (reacting_) {
        return reaction_.line;
    }
    if (timer_.phase() == focus::Phase::Work && !timer_.paused()) {
        return "Shh... we're focusing.";
    }
    // Around a holiday or birthday, once any welcome has been said: the day's
    // line on the day itself, a countdown before it, a fond word after.
    if (!engine_.welcoming()) {
        int days = 0;
        const pet::Occasion today = occasion_today(last_tick_ms_, &days, nullptr);
        if (today != pet::Occasion::None && days == 0) {
            return pet::occasion_line(today);
        }
        pet::occasion_chatter(today, days, chatter_, sizeof(chatter_));
        if (chatter_[0] != '\0') {
            return chatter_;
        }
    }
    return engine_.line();
}

bool Shell::take_focus_changed()
{
    const bool changed = focus_changed_;
    focus_changed_ = false;
    return changed;
}

Shell::Chime Shell::take_chime()
{
    const Chime chime = chime_;
    chime_ = Chime::None;
    return chime;
}

bool Shell::take_sleep_request()
{
    const bool requested = sleep_requested_;
    sleep_requested_ = false;
    return requested;
}

void Shell::attach_notes(notes::Book &book)
{
    notes_.emplace(book);
    book_ = &book;
}

void Shell::notes_updated()
{
    if (notes_) {
        const RefreshHint hint = notes_->book_changed();
        if (tool_ == Tool::Notes) {
            mark(hint);
        }
    }
}

bool Shell::take_notes_changed()
{
    return notes_ && notes_->take_changed();
}

void Shell::set_indoor(const env::Indoor &indoor)
{
    // Redraw only for a change the screen shows: a whole degree, a percent.
    const env::Units units = net_.fahrenheit ? env::Units::Fahrenheit : env::Units::Celsius;
    const bool shown_changed =
        indoor.valid != indoor_.valid ||
        std::lround(env::to_units(indoor.celsius, units)) != std::lround(env::to_units(indoor_.celsius, units)) ||
        std::lround(indoor.humidity) != std::lround(indoor_.humidity);
    indoor_ = indoor;
    if (shown_changed && environment_open()) {
        mark(RefreshHint::Small);
    }
}

void Shell::set_weather(const env::Weather &weather)
{
    weather_ = weather;
    if (environment_open() || (tab_ == Tab::Settings && !has_phone_zone_)) {
        mark(RefreshHint::Small);  // the weather, or the time zone taken from its place
    }
}

void Shell::set_survey(const net::Survey &survey, const bool *is_new, int new_count, int64_t at, uint32_t now_ms)
{
    survey_ = survey;
    for (int i = 0; i < net::kSurveyMax; ++i) {
        survey_new_[i] = is_new != nullptr && i < survey.count && is_new[i];
    }
    survey_new_count_ = new_count;
    surveyed_at_ = at;
    wifi_page_ = 0;
    if (new_count > 0) {
        react(engine_.on_networks_met(new_count, wall(now_ms)), now_ms, 6000);
        events_.push_back({wall_valid_ ? at : 0, state::EventKind::NetworksMet, new_count, 0});
    }
    if (wifi_open()) {
        mark(RefreshHint::Small);
    }
}

void Shell::networks_met(int new_count, int64_t at, uint32_t now_ms)
{
    if (new_count <= 0) {
        return;
    }
    // Same counter, reaction and Journal event as a survey's new networks
    // (plan §4.3): listening now also feeds "networks met".
    react(engine_.on_networks_met(new_count, wall(now_ms)), now_ms, 6000);
    events_.push_back({wall_valid_ ? at : 0, state::EventKind::NetworksMet, new_count, 0});
}

void Shell::networks_heard(int new_count)
{
    if (new_count > 0) {
        listen_new_ += new_count;
    }
}

int Shell::listen_finished(int64_t at, uint32_t now_ms)
{
    const int counted = listen_new_;
    listen_new_ = 0;
    networks_met(counted, at, now_ms);
    return counted;
}

void Shell::set_diagnosis(const net::Diagnosis &diagnosis)
{
    if (diagnosis.revision == diagnosis_.revision) {
        return;
    }
    diagnosis_ = diagnosis;
    if (wifi_open() && wifi_connection_) {
        mark(RefreshHint::Small);
    }
}

void Shell::set_listening(const net::Listening &listening, uint32_t now_ms)
{
    if (listening.revision == heard_.revision) {
        return;
    }
    // A new session starts from zero, so only a rise within one is a new burst.
    const bool burst = listening.running && listening.bursts > heard_.bursts;
    const bool met_pwn = listening.running && listening.pwn_seen > heard_.pwn_seen;
    const bool news = listening.running != heard_.running || listening.pinned != heard_.pinned ||
                      listening.bursts != heard_.bursts || listening.handshakes != heard_.handshakes ||
                      listening.notable_count != heard_.notable_count || listening.capturing != heard_.capturing ||
                      listening.capture_error != heard_.capture_error || listening.pwn_seen != heard_.pwn_seen;
    // While capturing, refresh the size and frame count more often than the
    // idle listen cadence.
    const uint32_t interval = heard_.capturing || listening.capturing ? 2000 : kListenRedrawMs;
    heard_ = listening;
    if (burst) {
        react(engine_.on_disconnect_burst(wall(now_ms)), now_ms, 6000);
    }
    if (met_pwn) {
        react(engine_.on_met_pwnagotchi(listening.pwn_seen, wall(now_ms)), now_ms, 6000);
    }
    if (wifi_open() && wifi_listen_ && (news || now_ms - heard_drawn_at_ >= interval)) {
        heard_drawn_at_ = now_ms;
        mark(RefreshHint::Small);
    }
}

void Shell::attach_journal(const state::Journal &journal)
{
    journal_ = &journal;
}

bool Shell::take_events(std::vector<state::Event> &out)
{
    if (events_.empty()) {
        return false;
    }
    out.swap(events_);
    events_.clear();
    return true;
}

void Shell::journal_updated()
{
    if (journal_open()) {
        mark(RefreshHint::Small);
    }
}

Shell::VoiceRequest Shell::take_voice_request()
{
    const VoiceRequest request = voice_request_;
    voice_request_ = VoiceRequest::None;
    return request;
}

void Shell::voice_started(uint32_t now_ms)
{
    recording_ = true;
    listening_ = true;
    react({Expression::Curious, hold_to_talk_ ? "Listening... let go of OK to save." : "Listening... tap Stop to save."},
          now_ms, 0);
}

void Shell::voice_stopped(bool saved, const char *line, uint32_t now_ms)
{
    recording_ = false;
    listening_ = false;
    hold_to_talk_ = false;
    react({saved ? Expression::Happy : Expression::Neutral, line}, now_ms, 4000);
}

void Shell::voice_noted(bool ok, uint32_t now_ms)
{
    react({ok ? Expression::Happy : Expression::Neutral,
           ok ? "Saved it in Notes." : "I couldn't save that into Notes. Are they full?"},
          now_ms, 4000);
}

void Shell::voice_added(bool ok, const char *line, bool can_undo, uint32_t now_ms)
{
    react({ok ? Expression::Happy : Expression::Neutral, line}, now_ms, 4000);
    voice_undo_ = can_undo ? voice_add_.name : std::string();
    mark(RefreshHint::Small);
}

// What the open note asks for, against the lists as they are now. Worked out
// again only when its text changes, so ticks survive a refreshed list.
void Shell::plan_voice()
{
    const auto note = std::find_if(voice_notes_.begin(), voice_notes_.end(),
                                   [&](const voice::Note &candidate) { return candidate.name == voice_open_; });
    const std::string planned = note != voice_notes_.end() ? note->name + '\n' + note->text : std::string();
    if (planned == voice_planned_) {
        return;
    }
    voice_planned_ = planned;
    voice_suggestion_ = {};
    voice_chosen_.clear();
    voice_lists_.clear();
    voice_list_at_ = 0;
    if (note == voice_notes_.end() || !note->has_text) {
        return;
    }
    std::vector<std::string> titles;
    if (book_ != nullptr) {
        for (const notes::Entry &entry : book_->entries) {
            if (entry.kind == notes::Kind::List) {
                titles.push_back(entry.title);
            }
        }
    }
    voice_suggestion_ = voice::suggest(note->text, titles);
    if (voice_suggestion_.items.empty()) {
        return;
    }
    voice_chosen_.assign(voice_suggestion_.items.size(), true);
    voice_lists_.emplace_back(voice_suggestion_.list, voice_suggestion_.new_list);
    for (const std::string &title : titles) {
        if (title != voice_suggestion_.list) {
            voice_lists_.emplace_back(title, false);
        }
    }
}

void Shell::set_voice_notes(std::vector<voice::Note> notes, bool card)
{
    voice_notes_ = std::move(notes);
    voice_card_ = card;
    voice_confirm_ = -1;
    if (std::none_of(voice_notes_.begin(), voice_notes_.end(),
                     [&](const voice::Note &note) { return note.name == voice_open_; })) {
        voice_open_.clear();  // deleted, perhaps from the phone page
    }
    plan_voice();  // the open note's text may have just arrived
    if (notes_) {
        notes_->set_voice_count(static_cast<int>(voice_notes_.size()));
    }
    if (tool_ == Tool::Voice || tool_ == Tool::Notes) {
        mark(RefreshHint::Small);
    }
}

void Shell::open_voice()
{
    tab_ = Tab::Tools;
    tool_ = Tool::Voice;
    voice_page_ = 0;
    voice_confirm_ = -1;
    voice_open_.clear();
    mark(RefreshHint::Page);
}

void Shell::open_wifi()
{
    tab_ = Tab::Tools;
    tool_ = Tool::Wifi;
    wifi_page_ = 0;
    mark(RefreshHint::Page);
    // A first look around, if nothing else is using the radio.
    if (survey_.revision == 0 && !wifi_connection_ && !wifi_listen_ && net_.activity == NetActivity::Off) {
        net_request_ = NetRequest::Survey;
    }
}

void Shell::open_nearby()
{
    tab_ = Tab::Tools;
    tool_ = Tool::Nearby;
    social_confirm_reset_ = false;
    mark(RefreshHint::Page);
}

void Shell::attach_social(const social::Encounters &met)
{
    encounters_ = &met;
}

void Shell::set_social(uint64_t pip_id, bool discoverable, bool scanning, uint32_t heard)
{
    const bool changed = pip_id != social_id_ || discoverable != social_discoverable_ ||
                         scanning != social_scanning_ || heard != social_heard_;
    social_id_ = pip_id;
    social_discoverable_ = discoverable;
    social_scanning_ = scanning;
    social_heard_ = heard;
    if (changed && nearby_open()) {
        mark(RefreshHint::Small);
    }
}

Shell::SocialRequest Shell::take_social_request()
{
    const SocialRequest request = social_request_;
    social_request_ = SocialRequest::None;
    return request;
}

void Shell::attach_sudoku(sudoku::Game &game)
{
    sudoku_.emplace(game);
}

bool Shell::take_sudoku_changed()
{
    return sudoku_ && sudoku_->take_changed();
}

void Shell::attach_life(state::LifeGame &game)
{
    life_.emplace(game);
}

bool Shell::take_life_changed()
{
    return life_ && life_->take_changed();
}

void Shell::attach_reader()
{
    reader_.emplace();
}

ReaderScreen::Request Shell::take_reader_request()
{
    return reader_ ? reader_->take_request() : ReaderScreen::Request::None;
}

void Shell::reader_updated(RefreshHint hint)
{
    if (reader_open()) {
        mark(hint);
    }
}

void Shell::open_reader()
{
    tab_ = Tab::Tools;
    tool_ = Tool::Reader;
    reader_->reset();
    focus_id_ = -1;
    mark(RefreshHint::Page);
}

void Shell::attach_images()
{
    images_.emplace();
}

ImagesScreen::Request Shell::take_images_request()
{
    return images_ ? images_->take_request() : ImagesScreen::Request::None;
}

void Shell::images_updated(RefreshHint hint)
{
    if (images_open()) {
        mark(hint);
    }
}

void Shell::open_images()
{
    tab_ = Tab::Tools;
    tool_ = Tool::Images;
    images_->reset();
    focus_id_ = -1;
    mark(RefreshHint::Page);
}

void Shell::set_sleep_choice(state::SleepShow show, const std::string &picture)
{
    if (show == screen_.sleep && picture == screen_.picture) {
        return;
    }
    screen_.sleep = show;
    screen_.picture = picture;
    screen_changed_ = true;
    if (images_open()) {
        mark(images_->full_screen() ? RefreshHint::Picture : RefreshHint::Small);
    }
}

void Shell::set_sleep_picture(const uint8_t *pixels, const gfx::PictureInfo &info)
{
    sleep_pixels_ = pixels;
    sleep_info_ = info;
}

void Shell::set_sleep_book(const BookSleep *book)
{
    if (book != nullptr) {
        sleep_book_ = *book;
    } else {
        sleep_book_.reset();
    }
}

void Shell::open_life(uint32_t now_ms)
{
    tab_ = Tab::Tools;
    tool_ = Tool::Life;
    life_->reset(now_ms);
    focus_id_ = -1;
    mark(RefreshHint::Page);
}

void Shell::open_sudoku(uint32_t now_ms)
{
    tab_ = Tab::Tools;
    tool_ = Tool::Sudoku;
    sudoku_->reset(now_ms);
    focus_id_ = -1;
    mark(RefreshHint::Page);
}

void Shell::leave_tool()
{
    tool_ = Tool::None;
    focus_id_ = -1;
    mark(RefreshHint::Page);
}

void Shell::attach_history(const env::History &history)
{
    history_ = &history;
}

void Shell::history_updated()
{
    if (environment_open() && env_history_) {
        mark(RefreshHint::Small);
    }
}

state::Zone Shell::local_zone() const
{
    if (has_phone_zone_) {
        return phone_zone_;
    }
    // The forecast carries its place's offset at the time it was fetched.
    return state::fixed_zone(weather_.valid ? weather_.utc_offset_s : 0);
}

void Shell::describe_zone(char *out, size_t size) const
{
    if (has_phone_zone_) {
        std::snprintf(out, size, "%s", net_.zone_name);
    } else if (weather_.valid) {
        char offset[16];
        state::format_offset(weather_.utc_offset_s, offset, sizeof(offset));
        std::snprintf(out, size, "%s, from the weather place", offset);
    } else {
        std::snprintf(out, size, "not set, so times are in UTC");
    }
}

void Shell::open_environment(uint32_t now_ms)
{
    tab_ = Tab::Tools;
    tool_ = Tool::Environment;
    env_history_ = false;
    mark(RefreshHint::Page);
    // Fresh weather on opening, if it's old and there's a way to get it.
    const bool stale = !weather_.valid || !wall_valid_ || wall(now_ms) - weather_.as_of >= env::kStaleS;
    if (stale && net_.wifi_saved && net_.place[0] != '\0' && net_.activity == NetActivity::Off) {
        net_request_ = NetRequest::SyncClock;
    }
}

PortalView Shell::portal_view() const
{
    PortalView portal;
    const bool portal_job = net_.activity == NetActivity::Portal;
    portal.open = portal_job && net_.address[0] != '\0';
    portal.joining = (portal_job && net_.address[0] == '\0') || portal_requested_;
    portal.address = net_.address;
    portal.pin = net_.pin;
    portal.line = portal.open || portal.joining ? "" : net_.portal_line;
    return portal;
}

Shell::NetRequest Shell::take_net_request()
{
    const NetRequest request = net_request_;
    net_request_ = NetRequest::None;
    return request;
}

gfx::Turn Shell::render_sleep(gfx::Canvas &canvas, uint32_t now_ms)
{
    // A picture (plan §4.5), when one is chosen and the caller loaded it. Not
    // on a nearly empty battery: then the screen asks to be charged (§3.6).
    const bool flat = power_ == state::BatteryLevel::Critical;
    const bool picture = !flat && state::shows_picture(screen_.sleep) && sleep_pixels_ != nullptr;
    const bool book = !flat && screen_.sleep == state::SleepShow::Book && sleep_book_.has_value();
    const gfx::Turn turn = picture ? picture_turn(sleep_info_.portrait()) : held_turn();
    shape(canvas, turn);
    SleepView view;
    view.battery_percent = status_.battery_percent;
    view.phase = timer_.phase();
    view.counting = timer_.counting();
    view.minutes_left = timer_.minutes_shown(wall(now_ms));
    since_[0] = '\0';
    if (wall_valid_) {
        state::format_clock(state::to_local(local_zone(), wall(now_ms)), net_.twelve_hour, since_, sizeof(since_));
    }
    view.since = since_;
    view.needs_charge = flat;
    view.outfit = pet::outfit_for(occasion(now_ms));
    sleep_outfit_ = view.outfit;
    if (picture) {
        std::memcpy(canvas.data(), sleep_pixels_, gfx::kGrayFrameBytes);
        if (screen_.sleep == state::SleepShow::PictureWithPip) {
            draw_sleep_badge(canvas, view);
        }
    } else if (book) {
        draw_book_sleep(canvas, view, *sleep_book_);
    } else {
        draw_sleep_screen(canvas, view);
    }
    targets_.clear();
    hint_ = RefreshHint::None;
    return turn;
}

void Shell::select_tab(Tab tab)
{
    if (tab != tab_) {
        journal_page_ = 0;
        confirm_forget_ = -1;
        settings_page_ = SettingsPage::List;
        phone_return_ = {};
        tab_ = tab;
        tool_ = Tool::None;
        mark(RefreshHint::Page);
    } else if (tool_ != Tool::None || settings_page_ != SettingsPage::List) {
        tool_ = Tool::None;  // tapping the current tab returns to its top
        settings_page_ = SettingsPage::List;
        confirm_forget_ = -1;
        phone_return_ = {};
        mark(RefreshHint::Page);
    }
}

void Shell::open_settings_page(SettingsPage page)
{
    tab_ = Tab::Settings;
    tool_ = Tool::None;
    settings_page_ = page;
    confirm_forget_ = -1;
    if (page != SettingsPage::Phone) {
        phone_return_ = {};
    }
    focus_id_ = -1;
    mark(RefreshHint::Page);
}

const char *Shell::phone_back_label() const
{
    if (settings_page_ != SettingsPage::Phone || !phone_return_.set) {
        return "← Settings";
    }
    if (phone_return_.tab == Tab::Settings) {
        return phone_return_.page == SettingsPage::Clock ? "← Clock" : "← Settings";
    }
    if (phone_return_.tab == Tab::Companion) {
        return "← Companion";
    }
    switch (phone_return_.tool) {
    case Tool::None:
        return "← Tools";
    case Tool::Reader:
        return "← Library";
    case Tool::Images:
        return "← Images";
    default:
        return "← Back";
    }
}

void Shell::open_phone_page(bool start)
{
    // Back returns here, unless that's Settings' own list.
    const bool from_list = tab_ == Tab::Settings && settings_page_ == SettingsPage::List;
    if (!(tab_ == Tab::Settings && settings_page_ == SettingsPage::Phone)) {
        phone_return_ = from_list ? PhoneReturn{} : PhoneReturn{true, tab_, tool_, settings_page_};
    }
    open_settings_page(SettingsPage::Phone);
    if (start && net_.ready && net_.wifi_saved && net_.activity == NetActivity::Off) {
        net_request_ = NetRequest::OpenPortal;
        portal_requested_ = true;
    }
}

void Shell::open_focus()
{
    tab_ = Tab::Tools;
    tool_ = Tool::Focus;
    mark(RefreshHint::Page);
}

void Shell::back()
{
    focus_id_ = -1;
    if (tab_ == Tab::Settings && tool_ == Tool::None && settings_page_ != SettingsPage::List) {
        confirm_forget_ = -1;
        if (settings_page_ == SettingsPage::Phone && phone_return_.set) {
            tab_ = phone_return_.tab;  // where the Phone page was opened from
            tool_ = phone_return_.tool;
            settings_page_ = phone_return_.page;
        } else {
            settings_page_ = SettingsPage::List;
        }
        phone_return_ = {};
        mark(RefreshHint::Page);
        return;
    }
    if (tool_ == Tool::Notes && notes_ && notes_->back()) {
        mark(RefreshHint::Page);
        return;
    }
    if (environment_open() && env_history_) {
        env_history_ = false;
        mark(RefreshHint::Page);
        return;
    }
    if (tool_ == Tool::Voice) {
        if (!voice_open_.empty()) {
            voice_open_.clear();  // back to the list
            voice_confirm_ = -1;
        } else {
            tool_ = Tool::Notes;  // the voice notes open from Notes
        }
        mark(RefreshHint::Page);
        return;
    }
    if (tool_ == Tool::Sudoku && sudoku_) {
        if (sudoku_->back()) {
            mark(RefreshHint::Small);
        } else {
            leave_tool();
        }
        return;
    }
    if (tool_ == Tool::Life && life_) {
        if (life_->back()) {
            mark(RefreshHint::Page);
        } else {
            leave_tool();
        }
        return;
    }
    if (tool_ == Tool::Images && images_) {
        if (images_->back()) {
            mark(RefreshHint::Page);
        } else {
            leave_tool();
        }
        return;
    }
    if (tool_ == Tool::Reader && reader_) {
        if (reader_->back()) {
            focus_id_ = -1;
            mark(RefreshHint::Page);
        } else {
            leave_tool();
        }
        return;
    }
    if (tool_ != Tool::None) {
        tool_ = Tool::None;
        mark(RefreshHint::Page);
    } else {
        select_tab(Tab::Companion);
    }
    mark(RefreshHint::Small);
}

void Shell::open_notes()
{
    tab_ = Tab::Tools;
    tool_ = Tool::Notes;
    notes_->reset();
    mark(RefreshHint::Page);
}

void Shell::move_focus(int step)
{
    const int count = targets_.size();
    if (count == 0) {
        return;
    }
    const int current = targets_.index_of(focus_id_);
    const int next = current < 0 ? (step > 0 ? 0 : count - 1) : (current + step + count) % count;
    focus_id_ = targets_.at(next).id;
    mark(RefreshHint::Small);
}

void Shell::react(const pet::Reaction &reaction, uint32_t now_ms, uint32_t duration_ms)
{
    reaction_ = reaction;
    reacting_ = true;
    blinking_ = false;
    reaction_until_ = now_ms + duration_ms;
    mark(RefreshHint::Small);
}

void Shell::end_reaction()
{
    reacting_ = false;
    mark(RefreshHint::Small);
}

void Shell::activate(int target_id, uint32_t now_ms)
{
    const int64_t now = wall(now_ms);
    if (target_id >= kTargetTabBase && target_id < kTargetTabBase + kTabCount) {
        select_tab(static_cast<Tab>(target_id - kTargetTabBase));
        return;
    }
    if (tool_ == Tool::Notes && notes_ && target_id >= kTargetNotesRowBase && target_id <= kTargetNotesVoice) {
        mark(notes_->activate(target_id, wall_valid_ ? now : 0));
        switch (notes_->take_request()) {
        case NotesScreen::Request::OpenPortal:
            net_request_ = NetRequest::OpenPortal;
            portal_requested_ = true;
            mark(RefreshHint::Small);
            break;
        case NotesScreen::Request::ClosePortal:
            net_request_ = NetRequest::ClosePortal;
            break;
        case NotesScreen::Request::OpenVoice:
            open_voice();
            break;
        case NotesScreen::Request::None:
            break;
        }
        return;
    }
    if (tool_ == Tool::Images && images_ && target_id >= kTargetImagesFirst && target_id <= kTargetImagesLast) {
        switch (target_id) {
        case kTargetImagesPhone:
            net_request_ = NetRequest::OpenPortal;
            mark(RefreshHint::Small);
            return;
        case kTargetImagesPhoneStop:
            net_request_ = NetRequest::ClosePortal;
            mark(RefreshHint::Small);
            return;
        case kTargetImagesSleepPip:
            set_sleep_choice(state::SleepShow::Pip, screen_.picture);
            mark(RefreshHint::Small);
            return;
        case kTargetImagesSleepBook:
            set_sleep_choice(state::SleepShow::Book, screen_.picture);
            mark(RefreshHint::Small);
            return;
        case kTargetImagesSleepPicture:
        case kTargetImagesSleepBoth:
            if (!screen_.picture.empty()) {
                set_sleep_choice(target_id == kTargetImagesSleepBoth ? state::SleepShow::PictureWithPip
                                                                      : state::SleepShow::Picture,
                                 screen_.picture);
                mark(RefreshHint::Small);
            }
            return;
        case kTargetImagesChange:
            screen_.change = state::next_change(screen_.change);
            screen_changed_ = true;
            mark(RefreshHint::Small);
            return;
        case kTargetImagesSleepThis:
            if (const std::string *file = images_->current()) {
                const state::SleepShow show =
                    state::shows_picture(screen_.sleep) ? screen_.sleep : state::SleepShow::Picture;
                set_sleep_choice(show, *file);
                react({Expression::Happy, "I'll dream of that one."}, now_ms, 3000);
                mark(RefreshHint::Picture);
            }
            return;
        default:
            break;
        }
        const bool was_picture = images_->full_screen();
        mark(images_->activate(target_id));
        if (images_->full_screen() != was_picture) {
            focus_id_ = -1;  // a whole new screen
        }
        return;
    }
    if (tool_ == Tool::Reader && reader_ && target_id == kTargetLibraryPhone) {
        open_phone_page(true);  // books come from the phone page; Back returns to the library
        return;
    }
    if (tool_ == Tool::Reader && reader_ && target_id == kTargetReaderSleepCover) {
        set_sleep_choice(state::SleepShow::Book, screen_.picture);
        react({Expression::Happy, "I'll dream of this book."}, now_ms, 3000);
        mark(RefreshHint::Small);
        return;
    }
    if (tool_ == Tool::Reader && reader_ && target_id >= kTargetReaderFirst && target_id <= kTargetReaderLast) {
        const bool was_turned = reader_->turned();
        mark(reader_->activate(target_id));
        if (reader_->turned() != was_turned) {
            focus_id_ = -1;  // the screen turned: the ring's target is gone
        }
        if (screen_.portrait && reader_->clockwise() == screen_.turned) {
            screen_.turned = !reader_->clockwise();  // turned around in the Reader: the screen follows
            screen_changed_ = true;
        }
        return;
    }
    if (tool_ == Tool::Life && life_ && target_id >= kTargetLifeFirst && target_id <= kTargetLifeLast) {
        mark(life_->activate(target_id, false, now_ms));
        if (life_->take_request() == LifeScreen::Request::Leave) {
            leave_tool();
        }
        return;
    }
    if (tool_ == Tool::Sudoku && sudoku_ && target_id >= kTargetSudokuCell && target_id <= kTargetSudokuNewNo) {
        mark(sudoku_->activate(target_id, now_ms));
        switch (sudoku_->take_request()) {
        case SudokuScreen::Request::Leave:
            leave_tool();
            break;
        case SudokuScreen::Request::Solved: {
            const uint32_t minutes = (sudoku_->game().played_s + 30) / 60;
            react(engine_.on_sudoku_solved(minutes, now), now_ms, kRewardMs);
            events_.push_back({wall_valid_ ? now : 0, state::EventKind::SudokuSolved,
                               static_cast<int32_t>(sudoku_->game().level), static_cast<int32_t>(minutes)});
            break;
        }
        case SudokuScreen::Request::None:
            break;
        }
        return;
    }
    if (tool_ == Tool::Voice && target_id >= kTargetVoiceDelete && target_id < kTargetVoiceDelete + kVoiceMaxRows) {
        voice_confirm_ = voice_page_ * voice_rows_ + (target_id - kTargetVoiceDelete);
        mark(RefreshHint::Small);
        return;
    }
    if (tool_ == Tool::Voice && target_id >= kTargetVoiceItem && target_id < kTargetVoiceItem + kVoiceChips) {
        const size_t i = static_cast<size_t>(target_id - kTargetVoiceItem);
        if (i < voice_chosen_.size()) {
            voice_chosen_[i] = !voice_chosen_[i];
            mark(RefreshHint::Small);
        }
        return;
    }
    if (tool_ == Tool::Voice && target_id >= kTargetVoiceOpen && target_id < kTargetVoiceOpen + kVoiceMaxRows) {
        const int i = voice_page_ * voice_rows_ + (target_id - kTargetVoiceOpen);
        if (i < static_cast<int>(voice_notes_.size())) {
            voice_open_ = voice_notes_[i].name;
            plan_voice();
            mark(RefreshHint::Page);
        }
        return;
    }
    if (wifi_open() && target_id >= kTargetWifiChannel + net::kHopFirst && target_id <= kTargetWifiChannel + net::kHopLast) {
        listen_channel_ = target_id - kTargetWifiChannel;  // stay on it, starting to listen if need be
        net_request_ = NetRequest::Listen;
        mark(RefreshHint::Small);
        return;
    }
    if (wifi_open() && target_id >= kTargetWifiCaptureNet && target_id < kTargetWifiCaptureNet + net::Listening::kNotable) {
        capture_req_filter_ = net::CaptureFilter::OneNetwork;  // capture just this notable network
        capture_req_index_ = target_id - kTargetWifiCaptureNet;
        net_request_ = NetRequest::StartCapture;
        mark(RefreshHint::Small);
        return;
    }
    if (target_id >= kTargetNetworkForget && target_id < kTargetNetworkForget + net::kMaxNetworks) {
        confirm_forget_ = target_id - kTargetNetworkForget;
        mark(RefreshHint::Small);
        return;
    }
    switch (target_id) {
    case kTargetBack:
        back();
        return;
    case kTargetPip: {
        pet::Reaction reaction = engine_.on_tickle(now);
        const pet::Occasion today = occasion(now_ms);
        if (today != pet::Occasion::None) {
            reaction.line = pet::occasion_tickle_line(today, engine_.state().tickles);
        }
        react(reaction, now_ms, 3000);
        return;
    }
    case kTargetPrimary:
    case kTargetToolBase + kToolFocus:
        open_focus();
        return;
    case kTargetToolBase + kToolNotes:
        if (notes_) {
            open_notes();
        }
        return;
    case kTargetToolBase + kToolEnvironment:
        open_environment(now_ms);
        return;
    case kTargetToolBase + kToolSudoku:
        if (sudoku_) {
            open_sudoku(now_ms);
        }
        return;
    case kTargetToolBase + kToolLife:
        if (life_) {
            open_life(now_ms);
        }
        return;
    case kTargetToolBase + kToolImages:
        if (images_) {
            open_images();
        }
        return;
    case kTargetToolBase + kToolReader:
        if (reader_) {
            open_reader();
        }
        return;
    case kTargetToolBase + kToolNearby:
        open_nearby();
        return;
    case kTargetToolBase + kToolJournal:
        tab_ = Tab::Tools;
        tool_ = Tool::Journal;
        journal_page_ = 0;
        mark(RefreshHint::Page);
        return;
    case kTargetNearbyDiscoverable:
        discoverable_wanted_ = !social_discoverable_;
        social_discoverable_ = discoverable_wanted_;  // optimistic; set_social() confirms
        social_request_ = SocialRequest::SetDiscoverable;
        mark(RefreshHint::Small);
        return;
    case kTargetNearbyLook:
        if (!social_scanning_) {
            social_scanning_ = true;  // optimistic
            social_heard_ = 0;
            social_request_ = SocialRequest::LookAround;
            mark(RefreshHint::Small);
        }
        return;
    case kTargetNearbyReset:
        social_confirm_reset_ = true;
        mark(RefreshHint::Page);
        return;
    case kTargetNearbyResetYes:
        social_confirm_reset_ = false;
        social_request_ = SocialRequest::ResetIdentity;
        mark(RefreshHint::Page);
        return;
    case kTargetNearbyResetNo:
        social_confirm_reset_ = false;
        mark(RefreshHint::Page);
        return;
    case kTargetEnvRefresh:
        net_request_ = NetRequest::SyncClock;
        mark(RefreshHint::Small);
        return;
    case kTargetEnvPlace:
        net_request_ = NetRequest::OpenPortal;
        portal_requested_ = true;
        mark(RefreshHint::Small);
        return;
    case kTargetEnvPhoneStop:
    case kTargetPhoneStop:
        net_request_ = NetRequest::ClosePortal;
        mark(RefreshHint::Small);
        return;
    case kTargetEnvHistory:
        env_history_ = true;
        mark(RefreshHint::Page);
        return;
    case kTargetZoneChange:  // the time zone comes from the phone page
        open_phone_page(true);
        return;
    case kTargetStatusPill:  // the phone page's pill
        open_phone_page(false);
        return;
    case kTargetPhonePage:
        open_phone_page(false);
        return;
    case kTargetPhoneOpen:
        open_phone_page(true);
        return;
    case kTargetClockPage:
    case kTargetAboutPage:
        open_settings_page(target_id == kTargetClockPage ? SettingsPage::Clock : SettingsPage::About);
        return;
    case kTargetClockBack:
    case kTargetAboutBack:
    case kTargetPhoneBack:
        back();
        return;
    case kTargetSecondary:  // Quick note, or Stop while recording
        hold_to_talk_ = false;
        voice_request_ = recording_ ? VoiceRequest::Stop : VoiceRequest::Start;
        return;
    case kTargetJournalUp:
    case kTargetJournalDown:
        journal_page_ += target_id == kTargetJournalDown ? 1 : -1;
        mark(RefreshHint::Small);
        return;
    case kTargetVoiceUp:
    case kTargetVoiceDown:
        voice_page_ += target_id == kTargetVoiceDown ? 1 : -1;
        mark(RefreshHint::Small);
        return;
    case kTargetVoiceNo:
        voice_confirm_ = -1;
        mark(RefreshHint::Small);
        return;
    case kTargetVoiceYes:
        if (voice_confirm_ >= 0 && voice_confirm_ < static_cast<int>(voice_notes_.size())) {
            voice_delete_ = voice_notes_[voice_confirm_].name;
            voice_request_ = VoiceRequest::Delete;
            if (voice_delete_ == voice_open_) {
                voice_open_.clear();
            }
        }
        voice_confirm_ = -1;
        mark(RefreshHint::Page);
        return;
    case kTargetVoiceDeleteOpen:
        for (size_t i = 0; i < voice_notes_.size(); ++i) {
            if (voice_notes_[i].name == voice_open_) {
                voice_confirm_ = static_cast<int>(i);
            }
        }
        mark(RefreshHint::Small);
        return;
    case kTargetVoiceSaveNote:
        if (!voice_open_.empty()) {
            voice_request_ = VoiceRequest::SaveAsNote;
        }
        return;
    case kTargetVoiceList:
        if (!voice_lists_.empty()) {
            voice_list_at_ = (voice_list_at_ + 1) % voice_lists_.size();
            voice_suggestion_.list = voice_lists_[voice_list_at_].first;
            voice_suggestion_.new_list = voice_lists_[voice_list_at_].second;
            mark(RefreshHint::Small);
        }
        return;
    case kTargetVoiceAddItems:
        voice_add_ = {};
        voice_add_.name = voice_open_;
        voice_add_.list = voice_suggestion_.list;
        voice_add_.new_list = voice_suggestion_.new_list;
        for (size_t i = 0; i < voice_suggestion_.items.size() && i < voice_chosen_.size(); ++i) {
            if (voice_chosen_[i]) {
                voice_add_.items.push_back(voice_suggestion_.items[i]);
            }
        }
        if (!voice_add_.name.empty() && !voice_add_.items.empty()) {
            voice_request_ = VoiceRequest::AddItems;
        }
        return;
    case kTargetVoiceUndo:
        if (!voice_undo_.empty() && voice_undo_ == voice_open_) {
            voice_request_ = VoiceRequest::UndoAdd;
        }
        return;
    case kTargetVoiceSend:
        voice_request_ = VoiceRequest::Transcribe;
        react({Expression::Curious, "Sending my voice notes to be written down..."}, now_ms, 4000);
        return;
    case kTargetWifiSetup:
        net_request_ = NetRequest::StartSetup;
        starting_setup_ = true;
        mark(RefreshHint::Small);
        return;
    case kTargetClockSync:
        net_request_ = NetRequest::SyncClock;
        mark(RefreshHint::Small);
        return;
    case kTargetNetworks:
        open_settings_page(SettingsPage::Wifi);
        return;
    case kTargetScreen:
        open_settings_page(SettingsPage::Screen);
        return;
    case kTargetVoicePage:
        open_settings_page(SettingsPage::Voice);
        return;
    case kTargetNetworksBack:
    case kTargetScreenBack:
    case kTargetVoicePageBack:
        back();
        return;
    case kTargetKeepAlways:
    case kTargetKeep30:
    case kTargetKeep7: {
        const int days = target_id == kTargetKeep30 ? 30 : target_id == kTargetKeep7 ? 7 : 0;
        if (days != voice_settings_.keep_days) {
            voice_settings_.keep_days = days;
            voice_settings_changed_ = true;
            mark(RefreshHint::Small);
        }
        return;
    }
    case kTargetScreenPortrait:
    case kTargetScreenLandscape: {
        const bool portrait = target_id == kTargetScreenPortrait;
        if (portrait != screen_.portrait) {
            screen_.portrait = portrait;
            // Portrait starts the way the Reader's pages have been turned.
            screen_.turned = portrait && reader_ ? !reader_->clockwise() : false;
            screen_changed_ = true;
            focus_id_ = -1;  // everything moved
            mark(RefreshHint::Page);
        }
        return;
    }
    case kTargetScreenOutfits:
        screen_.outfits = !screen_.outfits;
        screen_changed_ = true;
        mark(RefreshHint::Small);
        return;
    case kTargetScreenTurn:
        screen_.turned = !screen_.turned;
        if (screen_.portrait && reader_) {
            reader_->set_clockwise(!screen_.turned);  // the Reader's pages turn with the screen
        }
        screen_changed_ = true;
        focus_id_ = -1;
        mark(RefreshHint::Page);
        return;
    case kTargetWifiForget:
        confirm_forget_ = net::kMaxNetworks;
        mark(RefreshHint::Small);
        return;
    case kTargetForgetCancel:
        confirm_forget_ = -1;
        mark(RefreshHint::Small);
        return;
    case kTargetForgetConfirm:
        if (confirm_forget_ >= net::kMaxNetworks) {
            net_request_ = NetRequest::Forget;
        } else if (confirm_forget_ >= 0) {
            net_request_ = NetRequest::ForgetNetwork;
            forget_slot_ = confirm_forget_;
        }
        confirm_forget_ = -1;
        mark(RefreshHint::Small);
        return;
    case kTargetToolBase + kToolWifi:
        open_wifi();
        return;
    case kTargetWifiNearby:
    case kTargetWifiConnection:
    case kTargetWifiListen:
        wifi_connection_ = target_id == kTargetWifiConnection;
        wifi_listen_ = target_id == kTargetWifiListen;
        mark(RefreshHint::Page);
        return;
    case kTargetWifiListenStart:
    case kTargetWifiAllChannels:
        listen_channel_ = 0;
        net_request_ = NetRequest::Listen;
        mark(RefreshHint::Small);
        return;
    case kTargetWifiListenStop:
        net_request_ = NetRequest::StopListen;
        mark(RefreshHint::Small);
        return;
    case kTargetWifiCapture:
        if (heard_.capturing) {
            net_request_ = NetRequest::StopCapture;
        } else {
            capture_req_filter_ = capture_filter_;  // the chip's choice (all or management)
            capture_req_index_ = -1;
            net_request_ = NetRequest::StartCapture;
        }
        mark(RefreshHint::Small);
        return;
    case kTargetWifiCaptureFilter:
        // Cycle the chip between all frames and management-only. One-network is
        // chosen by tapping a network in the list.
        capture_filter_ =
            capture_filter_ == net::CaptureFilter::All ? net::CaptureFilter::Management : net::CaptureFilter::All;
        mark(RefreshHint::Small);
        return;
    case kTargetWifiScan:
        net_request_ = NetRequest::Survey;
        mark(RefreshHint::Small);
        return;
    case kTargetWifiCheck:
        net_request_ = NetRequest::Check;
        mark(RefreshHint::Small);
        return;
    case kTargetWifiUp:
    case kTargetWifiDown:
        wifi_page_ += target_id == kTargetWifiDown ? 1 : -1;
        mark(RefreshHint::Small);
        return;
    case kTargetSetupCancel:
        net_request_ = NetRequest::StopSetup;
        mark(RefreshHint::Small);
        return;
    case kTargetFocusLess:
    case kTargetFocusMore:
        timer_.adjust_minutes(target_id == kTargetFocusMore ? +1 : -1);
        break;
    case kTargetFocusStart:
        timer_.start_work(now);
        react(engine_.on_focus_started(now), now_ms, 3000);
        break;
    case kTargetFocusPause:
        timer_.pause(now);
        break;
    case kTargetFocusResume:
        timer_.resume(now);
        break;
    case kTargetFocusStop: {
        const bool was_work = timer_.phase() == focus::Phase::Work;
        timer_.stop();
        if (was_work) {
            react(engine_.on_focus_stopped(now), now_ms, 4000);
        }
        break;
    }
    case kTargetFocusBreak:
        timer_.start_break(now);
        break;
    case kTargetFocusFinish:
        timer_.finish();
        break;
    default:
        return;
    }
    focus_changed_ = true;
    mark(RefreshHint::Small);
}

bool Shell::handle(const input::Event &received, uint32_t now_ms)
{
    last_tick_ms_ = now_ms;  // render() draws times as of the latest event or tick
    input::Event event = in_frame(received, last_turn_);  // the targets are in the frame on screen
    const bool swipe = event.kind == Kind::SwipeLeft || event.kind == Kind::SwipeRight ||
                       event.kind == Kind::SwipeUp || event.kind == Kind::SwipeDown;
    if (swipe && life_open()) {
        event.kind = Kind::Tap;  // nothing to swipe to: a fast flick on a panel is a tap where it began
    }
    if (images_open() && images_->full_screen()) {
        // A picture: Up and Down step through them, OK brings up its bar, a
        // swipe across steps too; nothing records or changes tabs.
        if (swipe) {
            const int step = event.kind == Kind::SwipeLeft ? 1 : event.kind == Kind::SwipeRight ? -1 : 0;
            mark(images_->step(step));
            return hint_ != RefreshHint::None;
        }
        if (event.kind == Kind::LongTouch) {
            event.kind = Kind::Tap;
        }
        if (event.kind == Kind::ButtonClick) {
            mark(event.button == Button::Ok ? images_->toggle_bar() : images_->step(event.button == Button::Down ? 1 : -1));
            return hint_ != RefreshHint::None;
        }
        if (event.kind == Kind::ButtonLong && event.button == Button::Ok) {
            return hint_ != RefreshHint::None;  // no recording over a picture
        }
    }
    if (reader_open() && reader_->full_screen()) {
        // A book, turned: Up and Down turn its pages, OK opens its menu; a
        // swipe across the page turns it; nothing records or changes tabs.
        if (swipe) {
            mark(reader_->turn(reader_->swipe_step(event.kind)));
            return hint_ != RefreshHint::None;
        }
        if (event.kind == Kind::LongTouch) {
            event.kind = Kind::Tap;  // a slow tap still turns the page
        }
        if (event.kind == Kind::ButtonClick && reader_->on_page()) {
            if (event.button == Button::Ok) {
                activate(kTargetReaderMenu, now_ms);
            } else {
                mark(reader_->turn(event.button == Button::Down ? 1 : -1));
            }
            return hint_ != RefreshHint::None;
        }
        if (event.kind == Kind::ButtonClick && event.button == Button::Ok && focus_id_ < 0) {
            back();  // OK opened the menu, and closes it again; a book never goes straight home
            return hint_ != RefreshHint::None;
        }
        if (event.kind == Kind::ButtonLong && event.button == Button::Ok) {
            return hint_ != RefreshHint::None;  // no recording over a book
        }
    }
    switch (event.kind) {
    case Kind::ButtonClick:
        if (event.button == Button::Up) {
            move_focus(-1);
        } else if (event.button == Button::Down) {
            move_focus(+1);
        } else if (focus_id_ >= 0) {
            activate(focus_id_, now_ms);
        } else {
            // Nothing highlighted: home, as on Seeed's firmware.
            select_tab(Tab::Companion);
        }
        break;
    case Kind::ButtonLong:
        if (event.button == Button::Up) {
            back();
        } else if (event.button == Button::Ok && !recording_ && tool_ != Tool::Sudoku && tool_ != Tool::Life) {
            // Hold to talk, on OK as on Seeed's firmware: Pip listens from
            // Companion (or Focus) until OK is let go.
            if (tool_ != Tool::Focus) {
                select_tab(Tab::Companion);
            }
            focus_id_ = -1;
            hold_to_talk_ = true;
            voice_request_ = VoiceRequest::Start;
        }
        break;
    case Kind::ButtonsBoth:
        sleep_requested_ = true;  // the caller saves, draws the sleep screen and sleeps
        break;
    case Kind::ButtonUp:
        if (event.button == Button::Ok && hold_to_talk_) {
            hold_to_talk_ = false;
            if (recording_ || voice_request_ == VoiceRequest::Start) {
                voice_request_ = VoiceRequest::Stop;
            }
        }
        break;
    case Kind::Tap: {
        if (focus_id_ >= 0) {
            focus_id_ = -1;  // the focus ring is for button users
            mark(RefreshHint::Small);
        }
        const int target = targets_.find(event.x, event.y);
        if (target >= 0) {
            activate(target, now_ms);
        }
        break;
    }
    case Kind::SwipeLeft:
        // A tap on a small Sudoku cell can slide into a swipe; the life
        // counter has no tabs to swipe to.
        if (tool_ != Tool::Sudoku && tool_ != Tool::Life) {
            select_tab(static_cast<Tab>((static_cast<int>(tab_) + 1) % kTabCount));
        }
        break;
    case Kind::SwipeRight:
        if (tool_ != Tool::Sudoku && tool_ != Tool::Life) {
            select_tab(static_cast<Tab>((static_cast<int>(tab_) + kTabCount - 1) % kTabCount));
        }
        break;
    case Kind::LongTouch: {
        // Holding a life total's side for a second changes it by 10, with a
        // beep up or down at once: the screen takes a second to show it.
        const int target = targets_.find(event.x, event.y);
        const bool minus = target >= kTargetLifeMinus && target < kTargetLifeMinus + state::kLifeMaxPlayers;
        const bool plus = target >= kTargetLifePlus && target < kTargetLifePlus + state::kLifeMaxPlayers;
        if (life_open() && life_->in_game() && (minus || plus)) {
            focus_id_ = -1;
            const RefreshHint hint = life_->activate(target, true, now_ms);
            mark(hint);
            if (hint != RefreshHint::None && chime_ == Chime::None) {
                chime_ = plus ? Chime::LifeTenUp : Chime::LifeTenDown;
            }
        }
        break;
    }
    case Kind::ButtonDown:
    case Kind::SwipeUp:
    case Kind::SwipeDown:
        break;
    }
    return hint_ != RefreshHint::None;
}

bool Shell::tick(uint32_t now_ms)
{
    last_tick_ms_ = now_ms;
    const int64_t now = wall(now_ms);
    if (wall_valid_) {
        const Expression before = engine_.resting_expression();
        engine_.advance(now);
        if (engine_.resting_expression() != before) {
            mark(RefreshHint::Small);
        }
    }

    switch (timer_.update(now)) {
    case focus::Event::WorkFinished:
        react(engine_.on_focus_finished(timer_.completed_minutes(), now), now_ms, kRewardMs);
        events_.push_back({wall_valid_ ? now : 0, state::EventKind::FocusDone,
                           static_cast<int32_t>(timer_.completed_minutes()), 0});
        chime_ = Chime::WorkDone;
        focus_changed_ = true;
        break;
    case focus::Event::BreakFinished:
        react(engine_.on_break_finished(now), now_ms, 4000);
        chime_ = Chime::BreakDone;
        focus_changed_ = true;
        break;
    case focus::Event::None:
        break;
    }
    // A holiday tune (plan §3.11, 2026-11-20): once on the day itself, the
    // first time Pip is awake for it; never over another chime, a voice note
    // being recorded or a focus session.
    if (chime_ == Chime::None && !recording_ && !listening_ &&
        !(timer_.phase() == focus::Phase::Work && !timer_.paused())) {
        int days = 0;
        uint32_t key = 0;
        const pet::Occasion today = occasion_today(now_ms, &days, &key);
        if (today != pet::Occasion::None && days == 0 && key != engine_.state().tune_day) {
            engine_.tune_played(key);
            tune_occasion_ = today;
            chime_ = Chime::Holiday;
        }
    }
    const uint32_t minutes = timer_.minutes_shown(now);
    if (minutes != shown_minutes_) {
        mark(RefreshHint::Small);
    }

    if (reacting_ && !listening_ && static_cast<int32_t>(now_ms - reaction_until_) >= 0) {
        end_reaction();
        next_blink_at_ = now_ms + kBlinkIntervalMs;
    }
    if (blinking_) {
        if (static_cast<int32_t>(now_ms - next_blink_at_) >= 0) {
            blinking_ = false;
            next_blink_at_ = now_ms + kBlinkIntervalMs;
            mark(RefreshHint::Small);
        }
    } else if (can_blink()) {
        if (static_cast<int32_t>(now_ms - next_blink_at_) >= 0) {
            blinking_ = true;
            next_blink_at_ = now_ms + kBlinkLengthMs;
            mark(RefreshHint::Small);
        }
    } else if (static_cast<int32_t>(now_ms - next_blink_at_) >= 0) {
        next_blink_at_ = now_ms + kBlinkIntervalMs;  // keep the schedule fresh while blinking is off
    }
    if (life_ && life_->tick(now_ms) && life_open()) {
        mark(RefreshHint::Small);
    }
    if (refused_ && static_cast<int32_t>(now_ms - refused_until_) >= 0) {
        refused_ = false;
        mark(RefreshHint::Small);
    }
    return hint_ != RefreshHint::None;
}

bool Shell::can_blink() const
{
    const bool pip_visible = tab_ == Tab::Companion || tool_ == Tool::Focus;
    const bool focusing = timer_.phase() == focus::Phase::Work && !timer_.paused();
    return pip_visible && !reacting_ && !focusing;
}

uint32_t Shell::ms_until_next_tick(uint32_t now_ms) const
{
    uint32_t wait = kNoDeadlineMs;
    auto consider_ms = [&](uint32_t at) {
        const int32_t delta = static_cast<int32_t>(at - now_ms);
        wait = std::min<uint32_t>(wait, delta > 0 ? static_cast<uint32_t>(delta) : 0);
    };
    if (reacting_ && !listening_) {
        consider_ms(reaction_until_);
    } else if (blinking_ || can_blink()) {
        consider_ms(next_blink_at_);
    }
    if (life_open()) {
        wait = std::min(wait, life_->ms_until_next_tick(now_ms));  // a running change fading
    }
    if (refused_) {
        consider_ms(refused_until_);  // "Charge me first" leaves the status strip
    }
    const int64_t change = timer_.next_change(wall(now_ms));
    if (change > 0) {
        // First millisecond at which wall() reaches `change`.
        const int64_t at_ms = (change - (wall_valid_ ? wall_offset_ : 0)) * 1000;
        const int64_t delta = at_ms - static_cast<int64_t>(now_ms);
        wait = std::min<uint32_t>(wait, delta > 0 ? static_cast<uint32_t>(std::min<int64_t>(delta, kNoDeadlineMs)) : 0);
    }
    return wait;
}

void Shell::focus_job_label(uint32_t now_ms, char *out, size_t size) const
{
    const uint32_t minutes = timer_.minutes_shown(wall(now_ms));
    switch (timer_.phase()) {
    case focus::Phase::Work:
        std::snprintf(out, size, timer_.paused() ? "Focus paused" : "Focus %um", static_cast<unsigned>(minutes));
        break;
    case focus::Phase::Break:
        std::snprintf(out, size, timer_.paused() ? "Break paused" : "Break %um", static_cast<unsigned>(minutes));
        break;
    case focus::Phase::Done:
        std::snprintf(out, size, "Focus done!");
        break;
    case focus::Phase::Idle:
        out[0] = '\0';
        break;
    }
}

void Shell::set_screen(const state::ScreenPrefs &prefs)
{
    if (prefs.portrait != screen_.portrait || prefs.turned != screen_.turned) {
        mark(RefreshHint::Page);
    }
    screen_ = prefs;
}

bool Shell::take_screen_changed()
{
    const bool changed = screen_changed_;
    screen_changed_ = false;
    return changed;
}

gfx::Turn picture_turn(bool portrait_picture, bool turned)
{
    if (portrait_picture) {
        return turned ? gfx::Turn::PortraitCounter : gfx::Turn::PortraitClockwise;
    }
    return turned ? gfx::Turn::LandscapeFlipped : gfx::Turn::Landscape;
}

gfx::Turn Shell::picture_turn(bool portrait_picture) const
{
    return ui::picture_turn(portrait_picture, screen_.turned);
}

gfx::Turn Shell::held_turn() const
{
    if (screen_.portrait) {
        return screen_.turned ? gfx::Turn::PortraitCounter : gfx::Turn::PortraitClockwise;
    }
    return screen_.turned ? gfx::Turn::LandscapeFlipped : gfx::Turn::Landscape;
}

bool Shell::portrait_ready() const
{
    if (net_.update_percent >= 0) {
        return true;  // the firmware upload's message
    }
    // Everything has a portrait layout but a life counter game for three or
    // four: its table layout is the same however Pip lies.
    return !(tab_ == Tab::Tools && tool_ == Tool::Life && life_ && !life_->portrait_ok());
}

gfx::Turn Shell::frame_turn() const
{
    if (tool_ == Tool::Images && images_ && images_->full_screen()) {
        return picture_turn(images_->picture_portrait());  // a picture lies its own way
    }
    if (screen_.portrait && !portrait_ready()) {
        return gfx::Turn::Landscape;  // held sideways for this one, the way it has always been
    }
    return held_turn();
}

gfx::Turn Shell::render(gfx::Canvas &canvas)
{
    const gfx::Turn turn = frame_turn();
    shape(canvas, turn);
    last_turn_ = turn;
    if (reader_) {
        reader_->set_cover_asleep(screen_.sleep == state::SleepShow::Book);
    }
    draw_screen(canvas);
    return turn;
}

gfx::Turn Shell::render_message(gfx::Canvas &canvas, Expression face, const char *title, const char *body)
{
    const gfx::Turn turn = held_turn();
    shape(canvas, turn);
    draw_message_screen(canvas, face, title, body);
    return turn;
}

void Shell::draw_screen(gfx::Canvas &canvas)
{
    const uint32_t now_ms = last_tick_ms_;
    const int64_t now = wall(now_ms);
    shown_minutes_ = timer_.minutes_shown(now);

    targets_.clear();
    canvas.clear(gfx::Gray::White);
    if (net_.update_percent >= 0) {
        char body[128];
        std::snprintf(body, sizeof(body), "Receiving firmware %s from your phone: %d%%. Please keep me switched on.",
                      net_.update_version, net_.update_percent);
        draw_message_screen(canvas, Expression::Curious, "Updating...", body);
        hint_ = RefreshHint::None;
        return;
    }
    if (tool_ == Tool::Sudoku && sudoku_) {
        // The whole screen: no status strip or tab bar (plan §4.6's 450 px grid).
        sudoku_->render(canvas, targets_, face(), reacting_ ? reaction_.line : "");
        draw_focus(canvas);
        hint_ = RefreshHint::None;
        return;
    }
    if (tool_ == Tool::Life && life_) {
        life_->render(canvas, targets_, face());  // the whole screen, split between the players
        draw_focus(canvas);
        hint_ = RefreshHint::None;
        return;
    }
    if (tool_ == Tool::Images && images_ && images_->full_screen()) {
        ImagesView view;
        view.sleep = screen_.sleep;
        view.sleep_picture = &screen_.picture;
        images_->render(canvas, targets_, view);  // the whole screen, in its own shape
        draw_focus(canvas);
        hint_ = RefreshHint::None;
        return;
    }
    if (tool_ == Tool::Reader && reader_ && reader_->full_screen()) {
        reader_->render(canvas, targets_, face());  // a book, turned for reading, or Pip at work
        draw_focus(canvas);
        hint_ = RefreshHint::None;
        return;
    }

    const bool on_focus = tab_ == Tab::Tools && tool_ == Tool::Focus;
    const bool settings_page = tab_ == Tab::Settings && tool_ == Tool::None && settings_page_ != SettingsPage::List;
    status_.title = tool_ == Tool::Notes && notes_                ? notes_->back_label()
                    : tool_ == Tool::Voice                       ? (voice_open_.empty() ? "← Notes" : "← Voice notes")
                    : tool_ == Tool::Environment && env_history_ ? "← Environment"
                    : tool_ != Tool::None                        ? "← Tools"
                    : settings_page                              ? phone_back_label()
                                                                 : engine_.state().name.c_str();
    status_.title_is_back = tool_ != Tool::None || settings_page;
    focus_job_label(now_ms, job_, sizeof(job_));
    status_.job = (!on_focus && job_[0] != '\0') ? job_ : nullptr;
    if (status_.job == nullptr && tab_ != Tab::Settings && tool_ != Tool::Notes && tool_ != Tool::Environment &&
        tool_ != Tool::Wifi && net_.activity != NetActivity::Off) {
        status_.job = net_.activity == NetActivity::Setup       ? "Wi-Fi setup"
                      : net_.activity == NetActivity::Portal    ? "Phone page"
                      : net_.activity == NetActivity::Surveying ? "Scanning"
                      : net_.activity == NetActivity::Checking  ? "Checking"
                      : net_.activity == NetActivity::Transcribing ? "Voice notes"
                      : net_.activity == NetActivity::Listening    ? "Listening"
                                                                   : "Syncing";
    }
    // The phone page's pill opens Settings' Phone page (its PIN, and Stop).
    status_.job_is_target = status_.job != nullptr && net_.activity == NetActivity::Portal &&
                            std::strcmp(status_.job, "Phone page") == 0;
    // A low battery (plan §3.6): radio work refused just now, else the level.
    if (refused_) {
        status_.job = "Charge me first";
    } else if (status_.job == nullptr && !state::radio_allowed(power_)) {
        status_.job = "Low battery";
    }
    draw_status(canvas, status_, targets_);

    switch (tab_) {
    case Tab::Companion: {
        int days = 0;
        const pet::Occasion today = occasion_today(now_ms, &days, nullptr);
        if (const char *holiday = pet::occasion_headline(today, days)) {
            std::snprintf(headline_, sizeof(headline_), "%s", holiday);
        } else {
            std::snprintf(headline_, sizeof(headline_), "Hi, I'm %s!", engine_.state().name.c_str());
        }
        HomeModel home;
        home.pet_name = engine_.state().name.c_str();
        home.expression = face();
        home.headline = headline_;
        home.speech = speech();
        home.primary_action = timer_.active() || timer_.phase() == focus::Phase::Done ? "Focus..." : "Start focus";
        home.secondary_action = recording_ ? "Stop" : "Quick note";
        home.outfit = pet::outfit_for(today);
        home.occasion = today;
        draw_home_content(canvas, home, targets_);
        break;
    }
    case Tab::Tools:
        if (tool_ == Tool::Focus) {
            FocusView view;
            view.phase = timer_.phase();
            view.paused = timer_.paused();
            view.minutes = timer_.phase() == focus::Phase::Idle   ? timer_.work_minutes()
                           : timer_.phase() == focus::Phase::Done ? timer_.completed_minutes()
                                                                  : shown_minutes_;
            view.face = face();
            view.line = speech();
            draw_focus_content(canvas, view, targets_);
        } else if (tool_ == Tool::Notes && notes_) {
            notes_->render(canvas, portal_view(), targets_);
        } else if (tool_ == Tool::Environment) {
            const PortalView portal = portal_view();
            EnvView view;
            view.indoor = &indoor_;
            view.weather = &weather_;
            view.units = net_.fahrenheit ? env::Units::Fahrenheit : env::Units::Celsius;
            view.place = net_.place;
            view.problem = net_.weather_line;
            view.updating = net_.activity == NetActivity::Syncing;
            view.wifi_saved = net_.wifi_saved;
            view.now = wall_valid_ ? now : 0;
            view.zone = local_zone();
            view.twelve_hour = net_.twelve_hour;
            view.history = history_;
            view.show_history = env_history_;
            view.phone_open = portal.open;
            view.phone_joining = portal.joining;
            view.address = portal.address;
            view.pin = portal.pin;
            draw_env_content(canvas, view, targets_);
        } else if (tool_ == Tool::Voice) {
            VoiceView view;
            view.notes = &voice_notes_;
            view.card = voice_card_;
            view.zone = local_zone();
            view.twelve_hour = net_.twelve_hour;
            view.now = wall_valid_ ? now : 0;
            view.rows_per_page = voice_rows_ = voice_rows_for(canvas);
            voice_page_ = std::clamp(voice_page_, 0, voice_pages(view) - 1);
            view.page = voice_page_;
            view.confirm = voice_confirm_;
            for (size_t i = 0; i < voice_notes_.size(); ++i) {
                if (voice_notes_[i].name == voice_open_) {
                    view.open = static_cast<int>(i);
                }
            }
            view.suggestion = &voice_suggestion_;
            view.chosen = &voice_chosen_;
            view.can_undo = !voice_undo_.empty() && voice_undo_ == voice_open_;
            view.service = net_.voice_service[0] != '\0';
            view.sending = net_.activity == NetActivity::Transcribing || net_.activity == NetActivity::Syncing;
            view.service_line = net_.voice_line;
            draw_voice_content(canvas, view, targets_);
        } else if (tool_ == Tool::Wifi) {
            WifiView view;
            view.connection = wifi_connection_;
            view.listen = wifi_listen_;
            view.listening = &heard_;
            view.capture_filter = capture_filter_;
            view.survey = &survey_;
            view.is_new = survey_new_;
            view.net = &net_;
            view.new_count = survey_new_count_;
            view.surveyed_at = surveyed_at_;
            view.now = wall_valid_ ? now : 0;
            view.diagnosis = &diagnosis_;
            view.rows_per_page = wifi_rows_for(canvas);
            wifi_page_ = std::clamp(wifi_page_, 0, wifi_pages(view) - 1);
            view.page = wifi_page_;
            draw_wifi_content(canvas, view, targets_);
        } else if (tool_ == Tool::Reader && reader_) {
            reader_->render(canvas, targets_, face());  // the library
        } else if (tool_ == Tool::Images && images_) {
            ImagesView view;
            view.portal = portal_view();
            view.sleep = screen_.sleep;
            view.sleep_picture = &screen_.picture;
            view.change = screen_.change;
            images_->render(canvas, targets_, view);  // the list
        } else if (tool_ == Tool::Nearby) {
            NearbyView view;
            view.pip_id = social_id_;
            view.discoverable = social_discoverable_;
            view.scanning = social_scanning_;
            view.heard = social_heard_;
            view.met = encounters_;
            view.now = wall_valid_ ? now : 0;
            view.confirm_reset = social_confirm_reset_;
            draw_nearby_content(canvas, view, targets_);
        } else if (tool_ == Tool::Journal) {
            JournalView view;
            view.pet = &engine_.state();
            view.journal = journal_;
            if (sudoku_) {
                for (int wins : sudoku_->game().wins) {
                    view.sudoku_solved += wins;
                }
            }
            view.voice_waiting = voice::waiting(voice_notes_);
            view.zone = local_zone();
            view.twelve_hour = net_.twelve_hour;
            view.now = wall_valid_ ? now : 0;
            view.rows_per_page = journal_rows_for(canvas);
            journal_page_ = std::clamp(journal_page_, 0, journal_pages(view) - 1);
            view.page = journal_page_;
            draw_journal_content(canvas, view, targets_);
        } else {
            draw_tools_grid(canvas, targets_, notes_.has_value(), sudoku_.has_value(), life_.has_value(),
                            reader_.has_value(), images_.has_value());
        }
        break;
    case Tab::Settings:
        if (net_.activity == NetActivity::Setup) {
            draw_setup_content(canvas, net_, targets_);
        } else {
            SettingsView view;
            view.net = &net_;
            view.page = settings_page_;
            view.clock_known = wall_valid_;
            view.confirm_forget = confirm_forget_;
            view.starting_setup = starting_setup_;
            view.zone = local_zone();
            view.twelve_hour = net_.twelve_hour;
            describe_zone(zone_text_, sizeof(zone_text_));
            view.zone_text = zone_text_;
            std::snprintf(zone_short_, sizeof(zone_short_), "%s",
                          has_phone_zone_   ? net_.zone_name
                          : weather_.valid ? "zone from the weather place"
                                           : "no time zone yet");
            view.zone_short = zone_short_;
            view.portal = portal_view();
            view.portrait = screen_.portrait;
            view.turned = screen_.turned;
            view.outfits = screen_.outfits;
            view.keep_days = voice_settings_.keep_days;
            const int month = month_at(last_tick_ms_);
            view.usage_minutes =
                month > 0 ? static_cast<int>((voice::usage_in(voice_settings_, month) + 30) / 60) : -1;
            view.about = about_;
            view.battery_percent = status_.battery_percent;
            view.pet_name = engine_.state().name.c_str();
            view.hatched_at = engine_.state().hatched_at;
            view.now = wall_valid_ ? now : 0;
            draw_settings_content(canvas, view, targets_);
        }
        break;
    }
    draw_tabs(canvas, tab_, targets_);

    draw_focus(canvas);
    hint_ = RefreshHint::None;
}

void Shell::draw_focus(gfx::Canvas &canvas)
{
    const int focused = targets_.index_of(focus_id_);
    if (focused >= 0) {
        const gfx::Rect &target = targets_.at(focused).rect;
        // Tab targets span the whole cell; ring the pill drawn inside it.
        const bool is_tab = focus_id_ >= kTargetTabBase && focus_id_ < kTargetTabBase + kTabCount;
        draw_focus_ring(canvas, is_tab ? tab_pill(canvas, target) : target);
    } else {
        focus_id_ = -1;
    }
}

}  // namespace pip::ui
