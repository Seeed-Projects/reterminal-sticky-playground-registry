#pragma once

#include <cstdint>
#include <string>
#include <vector>

// How Pip's screen is held (plan §3.16): landscape, as Pip has always been,
// or portrait, each turnable for the other hand or the buttons' other side.
// And what the screen shows while Pip sleeps (§4.5): snoozing Pip, a
// picture, the picture with a small Pip, or the cover of the book being read;
// whether the pictures on the card take turns; and whether Pip dresses up
// around holidays (§3.11). Saved as screen.json (version 2; version 1 had no
// sleep choice); carried in backups.
namespace pip::state {

enum class SleepShow : uint8_t { Pip, Picture, PictureWithPip, Book };
const char *sleep_show_name(SleepShow show);  // "pip", "picture", "both", "book"
// A picture from pip/images (alone or with Pip).
inline bool shows_picture(SleepShow show)
{
    return show == SleepShow::Picture || show == SleepShow::PictureWithPip;
}
// The choice a name stands for; false for a name it isn't.
bool sleep_show_from_name(const std::string &name, SleepShow &show);

// When the sleep picture changes to the next one on the card: never, each
// time Pip goes to sleep, or after an hour or a day (then also while asleep,
// on a timer wake).
enum class PictureChange : uint8_t { Never, EachSleep, Hourly, Daily };
const char *picture_change_name(PictureChange change);  // "never", "sleep", "hour", "day"
bool picture_change_from_name(const std::string &name, PictureChange &change);
// The one after it, for a button that steps through them.
PictureChange next_change(PictureChange change);
// How long a picture stays: 0 for EachSleep, -1 for Never.
int64_t change_period_s(PictureChange change);
// A timer wake may come this much early (the sleep timer runs fast, and
// wakes fall on the half hour) and still change the picture.
inline constexpr int64_t kChangeEarlyS = 5 * 60;
// Whether a picture shown since `shown_at` (epoch seconds; 0 when unknown)
// is due for a change at `at`. EachSleep is never due on a timer: it changes
// as Pip falls asleep. An unknown start is never due: its period starts now.
bool picture_due(PictureChange change, int64_t shown_at, int64_t at);
// The picture after `current` among `names` (sorted as the Images tool
// lists them, ignoring case), going round to the first; `current` needn't
// be among them (it may have been deleted). "" when there are none.
std::string next_picture(const std::vector<std::string> &names, const std::string &current);

struct ScreenPrefs {
    uint32_t seq = 0;       // grows with every save; the newest valid copy wins
    bool portrait = false;  // the whole UI held upright
    bool turned = false;    // turned around: portrait counter-clockwise, or landscape upside down
    SleepShow sleep = SleepShow::Pip;
    std::string picture;    // the sleep picture's file in pip/images; "" for none (kept while Book is shown)
    PictureChange change = PictureChange::Never;
    bool outfits = true;    // holiday outfits (Settings: Seasonal / Off)
};

// A new Pip's screen, before anything is saved: upright, as Seeed's own
// firmware starts (the user's choice, 2026-12-15). Not turned, so the
// Reader's pages turn clockwise to match. ScreenPrefs{} itself stays
// landscape, as the host tests assume.
ScreenPrefs fresh_screen();

std::string to_json(const ScreenPrefs &prefs);
bool from_json(const std::string &json, ScreenPrefs &out);
// The valid copy with the highest seq (its index in `copies`), or -1.
int load_newest(const std::vector<std::string> &copies, ScreenPrefs &out);

}  // namespace pip::state
