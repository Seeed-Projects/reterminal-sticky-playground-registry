#pragma once

#include <cstddef>
#include <cstdint>

// Holiday outfits (docs/ARCHITECTURE_PLAN.md §3.11, the user's request of
// 2026-11-12): around a holiday, Pip wears something for it on the Companion
// page and the sleep screen. Cosmetic only, never gated. Host-buildable.
//
// The user chose the holidays and how long (2026-11-19): New Year's,
// Valentine's Day, St. Patrick's Day, Easter, the Fourth of July, Halloween,
// Thanksgiving and the winter holidays, each for a few days around the day
// (Halloween and the winter holidays a little longer), plus Pip's hatch day
// and the user's own birthday. Dates are the local calendar; with the clock
// unknown, Pip wears nothing.
namespace pip::pet {

enum class Occasion : uint8_t {
    None,
    NewYear,
    Valentines,
    StPatricks,
    Easter,
    IndependenceDay,
    Halloween,
    Thanksgiving,
    WinterHolidays,
    HatchDay,
    Birthday,
};

enum class Outfit : uint8_t {
    None,
    PartyHat,    // New Year's, hatch day, birthdays
    Hearts,      // Valentine's Day
    Shamrock,    // St. Patrick's Day: a little hat with a shamrock
    BunnyEars,   // Easter
    StarHat,     // the Fourth of July
    WitchHat,    // Halloween
    PilgrimHat,  // Thanksgiving
    Scarf,       // the winter holidays
};

// A day of the year; month 0 when unset.
struct MonthDay {
    int month = 0;
    int day = 0;
};

const char *occasion_name(Occasion occasion);
Outfit outfit_for(Occasion occasion);

// The occasion for the local date (year, month 1-12, day 1-31). On a hatch
// day or birthday itself, that wins; otherwise a holiday's few days; then the
// day either side of a hatch day or birthday. None when nothing is on.
Occasion occasion_on(int year, int month, int day, MonthDay hatch, MonthDay birthday);

// Whether the date is the occasion's own day (Pip says something), rather
// than one of the days around it.
bool is_the_day(Occasion occasion, int year, int month, int day, MonthDay hatch, MonthDay birthday);

// What Pip says on the day itself.
const char *occasion_line(Occasion occasion);

// How many days the date is past the occasion's own day: negative before it,
// 0 on it. Only meaningful for the occasion occasion_on() gave for the date.
int days_from(Occasion occasion, int year, int month, int day, MonthDay hatch, MonthDay birthday);

// More pizazz (the user's request, 2026-11-20): the Companion headline around
// an occasion ("Halloween soon!", "Happy Halloween!"), or nullptr for Pip's
// own. `days` as days_from() gives it.
const char *occasion_headline(Occasion occasion, int days);

// What Pip says on the days around an occasion, not the day itself: a
// countdown before it ("3 more sleeps until Halloween. Boo!"), a fond word
// after. Writes into `out`; empty for None or the day itself.
void occasion_chatter(Occasion occasion, int days, char *out, size_t size);

// A tickle's line while an occasion is on; `tickles` picks one of two.
const char *occasion_tickle_line(Occasion occasion, uint32_t tickles);

// A short original tune for the day itself (pitch in Hz, 0 a rest), at most
// kMaxTuneNotes notes. Returns the count; 0 for None.
struct Note {
    uint16_t hz;
    uint16_t ms;
};
inline constexpr size_t kMaxTuneNotes = 16;
size_t occasion_tune(Occasion occasion, const Note **notes);

// Easter Sunday of a Gregorian year (the anonymous Gregorian algorithm).
MonthDay easter(int year);
// The fourth Thursday of November.
int thanksgiving_day(int year);
// Days in a month, for checking a birthday (February has 29).
int days_in_month(int month);

}  // namespace pip::pet
