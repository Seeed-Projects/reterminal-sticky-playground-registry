#pragma once

#include <cstdint>

#include "pip/focus/timer.h"
#include "pip/gfx/canvas.h"
#include "pip/gfx/gray_image.h"
#include "pip/state/pet_state.h"
#include "pip/state/zone.h"
#include "pip/ui/hit.h"
#include "pip/ui/pip_art.h"

// Content-area screens for the Tools and Journal tabs.
namespace pip::ui {

// Tools grid: tile targets are kTargetToolBase + index; only available tools
// get a target.
inline constexpr int kTargetToolBase = 200;
// In order of use, roughly as Seeed's own launcher has them (Notes first):
// everyday things, then time and games, then the radios.
inline constexpr int kToolNotes = 0;
inline constexpr int kToolReader = 1;
inline constexpr int kToolImages = 2;
inline constexpr int kToolEnvironment = 3;
inline constexpr int kToolFocus = 4;
inline constexpr int kToolJournal = 5;
inline constexpr int kToolSudoku = 6;
inline constexpr int kToolLife = 7;
inline constexpr int kToolWifi = 8;
inline constexpr int kToolNearby = 9;
inline constexpr int kToolCount = 10;

// Ten tools: four across and three down in landscape, two across in portrait.
void draw_tools_grid(gfx::Canvas &canvas, HitList &targets, bool notes_ready, bool sudoku_ready, bool life_ready,
                     bool reader_ready, bool images_ready = false);

// Focus screen targets.
inline constexpr int kTargetFocusLess = 300;
inline constexpr int kTargetFocusMore = 301;
inline constexpr int kTargetFocusStart = 302;
inline constexpr int kTargetFocusPause = 303;
inline constexpr int kTargetFocusResume = 304;
inline constexpr int kTargetFocusStop = 305;
inline constexpr int kTargetFocusBreak = 306;
inline constexpr int kTargetFocusFinish = 307;

struct FocusView {
    focus::Phase phase = focus::Phase::Idle;
    bool paused = false;
    uint32_t minutes = 25;  // the big number
    Expression face = Expression::Neutral;
    const char *line = "";
};

void draw_focus_content(gfx::Canvas &canvas, const FocusView &view, HitList &targets);


// The whole-screen image left on the panel during deep sleep.
struct SleepView {
    int battery_percent = -1;
    focus::Phase phase = focus::Phase::Idle;
    bool counting = false;      // a session or break will wake Pip to chime
    uint32_t minutes_left = 0;
    const char *since = "";  // local time Pip fell asleep ("9:14 pm"); "" when the clock is unknown
    // The battery is nearly empty (plan §3.6): no timer wakes, so no chime;
    // the screen asks to be charged.
    bool needs_charge = false;
    // What Pip wears to sleep around a holiday (plan §3.11).
    Outfit outfit = Outfit::None;
};

void draw_sleep_screen(gfx::Canvas &canvas, const SleepView &view);
// The sleep picture's corner (plan §4.5, "picture with Pip"): a small
// snoozing Pip with when it fell asleep and the battery.
void draw_sleep_badge(gfx::Canvas &canvas, const SleepView &view);

// The book being read, for the sleep screen (plan §4.5, "a book cover").
struct BookSleep {
    const char *title = "";
    const char *author = "";
    int percent = -1;      // how far in; -1 unknown
    gfx::GrayView cover;   // in 256 grays; empty: a plain cover with the title
};
// The most room the cover gets (upright; lying down it gets 320 × 432). The
// Reader keeps each book's sleep cover at this size, so drawing an upright
// sleep screen never resizes it.
inline constexpr int kBookSleepCoverW = 432;
inline constexpr int kBookSleepCoverH = 560;
// Its cover in four grays, with the title, how far in, and a small snoozing
// Pip with when it fell asleep and the battery. Both orientations.
void draw_book_sleep(gfx::Canvas &canvas, const SleepView &view, const BookSleep &book);

// A cover for a book without a picture: an outlined book with its title
// (and author, when there's room), or just its first letter when small.
void draw_plain_cover(gfx::Canvas &canvas, const gfx::Rect &box, const char *title, const char *author);

// A whole-screen message from Pip (e.g. "Updating...").
void draw_message_screen(gfx::Canvas &canvas, Expression face, const char *title, const char *body);

}  // namespace pip::ui
