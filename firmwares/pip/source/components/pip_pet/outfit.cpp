#include "pip/pet/outfit.h"

#include <cstdio>

#include "pip/state/clock.h"

namespace pip::pet {
namespace {

// A holiday's window: from `before` days ahead of it through `after` days past.
struct Window {
    Occasion occasion;
    int before;
    int after;
};

constexpr Window kWindows[] = {
    {Occasion::NewYear, 3, 1},          // Dec 29 - Jan 2
    {Occasion::Valentines, 3, 1},
    {Occasion::StPatricks, 3, 1},
    {Occasion::Easter, 3, 1},           // Thursday to Monday
    {Occasion::IndependenceDay, 3, 1},
    {Occasion::Halloween, 7, 1},        // a little longer: Oct 24 - Nov 1
    {Occasion::Thanksgiving, 3, 1},     // Monday to Friday
    {Occasion::WinterHolidays, 7, 3},   // a little longer: Dec 18 - Dec 28
};

bool leap(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

int64_t day_number(int year, int month, int day)
{
    state::CivilTime time;
    time.year = year;
    time.month = month;
    time.day = day;
    return state::to_epoch(time) / 86400;
}

// The holiday's date in a year.
MonthDay date_of(Occasion occasion, int year)
{
    switch (occasion) {
    case Occasion::NewYear:
        return {1, 1};
    case Occasion::Valentines:
        return {2, 14};
    case Occasion::StPatricks:
        return {3, 17};
    case Occasion::Easter:
        return easter(year);
    case Occasion::IndependenceDay:
        return {7, 4};
    case Occasion::Halloween:
        return {10, 31};
    case Occasion::Thanksgiving:
        return {11, thanksgiving_day(year)};
    case Occasion::WinterHolidays:
        return {12, 25};
    default:
        return {};
    }
}

// A personal day in a year: February 29 falls on the 28th in other years.
MonthDay personal_in(MonthDay day, int year)
{
    if (day.month == 2 && day.day == 29 && !leap(year)) {
        return {2, 28};
    }
    return day;
}

bool valid(MonthDay day)
{
    return day.month >= 1 && day.month <= 12 && day.day >= 1 && day.day <= days_in_month(day.month);
}

constexpr int64_t kFar = 1000;  // days: no occasion near

// How many days `today` is past the nearest of a date in last, this and next
// year (negative before it). `date_in(year)` gives the date in a year.
template <typename DateIn>
int64_t offset_from(int64_t today, int year, DateIn date_in)
{
    int64_t best = kFar;
    for (int y = year - 1; y <= year + 1; ++y) {
        const MonthDay d = date_in(y);
        const int64_t offset = today - day_number(y, d.month, d.day);
        if ((offset < 0 ? -offset : offset) < (best < 0 ? -best : best)) {
            best = offset;
        }
    }
    return best;
}

int64_t offset_from_personal(int64_t today, int year, MonthDay day)
{
    return valid(day) ? offset_from(today, year, [day](int y) { return personal_in(day, y); }) : kFar;
}

int64_t offset_from_holiday(int64_t today, int year, Occasion occasion)
{
    return offset_from(today, year, [occasion](int y) { return date_of(occasion, y); });
}

}  // namespace

const char *occasion_name(Occasion occasion)
{
    switch (occasion) {
    case Occasion::None:
        return "none";
    case Occasion::NewYear:
        return "New Year's";
    case Occasion::Valentines:
        return "Valentine's Day";
    case Occasion::StPatricks:
        return "St. Patrick's Day";
    case Occasion::Easter:
        return "Easter";
    case Occasion::IndependenceDay:
        return "the Fourth of July";
    case Occasion::Halloween:
        return "Halloween";
    case Occasion::Thanksgiving:
        return "Thanksgiving";
    case Occasion::WinterHolidays:
        return "the winter holidays";
    case Occasion::HatchDay:
        return "Pip's hatch day";
    case Occasion::Birthday:
        return "your birthday";
    }
    return "?";
}

Outfit outfit_for(Occasion occasion)
{
    switch (occasion) {
    case Occasion::NewYear:
    case Occasion::HatchDay:
    case Occasion::Birthday:
        return Outfit::PartyHat;
    case Occasion::Valentines:
        return Outfit::Hearts;
    case Occasion::StPatricks:
        return Outfit::Shamrock;
    case Occasion::Easter:
        return Outfit::BunnyEars;
    case Occasion::IndependenceDay:
        return Outfit::StarHat;
    case Occasion::Halloween:
        return Outfit::WitchHat;
    case Occasion::Thanksgiving:
        return Outfit::PilgrimHat;
    case Occasion::WinterHolidays:
        return Outfit::Scarf;
    case Occasion::None:
        break;
    }
    return Outfit::None;
}

Occasion occasion_on(int year, int month, int day, MonthDay hatch, MonthDay birthday)
{
    if (month < 1 || month > 12 || day < 1 || day > 31) {
        return Occasion::None;
    }
    const int64_t today = day_number(year, month, day);
    const int64_t to_birthday = offset_from_personal(today, year, birthday);
    const int64_t to_hatch = offset_from_personal(today, year, hatch);
    // The day itself: the user's birthday, then Pip's hatch day.
    if (to_birthday == 0) {
        return Occasion::Birthday;
    }
    if (to_hatch == 0) {
        return Occasion::HatchDay;
    }
    for (const Window &window : kWindows) {
        const int64_t offset = offset_from_holiday(today, year, window.occasion);
        if (offset >= -window.before && offset <= window.after) {
            return window.occasion;
        }
    }
    // The day either side of a personal day.
    if (to_birthday >= -1 && to_birthday <= 1) {
        return Occasion::Birthday;
    }
    if (to_hatch >= -1 && to_hatch <= 1) {
        return Occasion::HatchDay;
    }
    return Occasion::None;
}

bool is_the_day(Occasion occasion, int year, int month, int day, MonthDay hatch, MonthDay birthday)
{
    if (occasion == Occasion::None) {
        return false;
    }
    const int64_t today = day_number(year, month, day);
    if (occasion == Occasion::Birthday) {
        return offset_from_personal(today, year, birthday) == 0;
    }
    if (occasion == Occasion::HatchDay) {
        return offset_from_personal(today, year, hatch) == 0;
    }
    return offset_from_holiday(today, year, occasion) == 0;
}

const char *occasion_line(Occasion occasion)
{
    switch (occasion) {
    case Occasion::NewYear:
        return "Happy New Year! I found my party hat.";
    case Occasion::Valentines:
        return "Happy Valentine's Day! Hearts for you.";
    case Occasion::StPatricks:
        return "Happy St. Patrick's Day! Feeling lucky.";
    case Occasion::Easter:
        return "Happy Easter! Hop, hop.";
    case Occasion::IndependenceDay:
        return "Happy Fourth of July!";
    case Occasion::Halloween:
        return "Happy Halloween! Boo!";
    case Occasion::Thanksgiving:
        return "Happy Thanksgiving! I'm thankful for you.";
    case Occasion::WinterHolidays:
        return "Happy holidays! It's snowing in here.";
    case Occasion::HatchDay:
        return "It's my hatch day! Thanks for having me.";
    case Occasion::Birthday:
        return "Happy birthday to you!";
    case Occasion::None:
        break;
    }
    return "";
}

int days_from(Occasion occasion, int year, int month, int day, MonthDay hatch, MonthDay birthday)
{
    if (occasion == Occasion::None) {
        return 0;
    }
    const int64_t today = day_number(year, month, day);
    int64_t offset = 0;
    if (occasion == Occasion::Birthday) {
        offset = offset_from_personal(today, year, birthday);
    } else if (occasion == Occasion::HatchDay) {
        offset = offset_from_personal(today, year, hatch);
    } else {
        offset = offset_from_holiday(today, year, occasion);
    }
    return offset >= kFar || offset <= -kFar ? 0 : static_cast<int>(offset);
}

const char *occasion_headline(Occasion occasion, int days)
{
    // Each fits the Companion headline (bold 40, 368 px in landscape); test_occasion_extras checks.
    if (days < 0) {
        switch (occasion) {
        case Occasion::NewYear:
            return days == -1 ? "New Year's Eve!" : "New Year soon!";
        case Occasion::Valentines:
            return "Hearts soon!";
        case Occasion::StPatricks:
            return "Feeling lucky!";
        case Occasion::Easter:
            return "Easter soon!";
        case Occasion::IndependenceDay:
            return "Fireworks soon!";
        case Occasion::Halloween:
            return "Spooky season!";
        case Occasion::Thanksgiving:
            return "Gobble gobble!";
        case Occasion::WinterHolidays:
            return "Holidays soon!";
        case Occasion::HatchDay:
            return "Hatch day eve!";
        case Occasion::Birthday:
            return "Birthday eve!";
        case Occasion::None:
            break;
        }
        return nullptr;
    }
    if (days > 0 && occasion != Occasion::NewYear && occasion != Occasion::WinterHolidays) {
        return nullptr;  // the day after: Pip's own headline, with a fond word below
    }
    switch (occasion) {
    case Occasion::NewYear:
        return "New Year, yay!";
    case Occasion::Valentines:
        return "Hearts for you!";
    case Occasion::StPatricks:
        return "Happy St. Pat's!";
    case Occasion::Easter:
        return "Happy Easter!";
    case Occasion::IndependenceDay:
        return "Happy Fourth!";
    case Occasion::Halloween:
        return "It's Halloween!";
    case Occasion::Thanksgiving:
        return "Gobble gobble!";
    case Occasion::WinterHolidays:
        return "Happy holidays!";
    case Occasion::HatchDay:
        return "Hatch day, yay!";
    case Occasion::Birthday:
        return "Happy birthday!";
    case Occasion::None:
        break;
    }
    return nullptr;
}

void occasion_chatter(Occasion occasion, int days, char *out, size_t size)
{
    if (size == 0) {
        return;
    }
    out[0] = '\0';
    if (occasion == Occasion::None || days == 0) {
        return;
    }
    if (days == -1) {
        const char *eve = "";
        switch (occasion) {
        case Occasion::NewYear:
            eve = "It's New Year's Eve! One more sleep.";
            break;
        case Occasion::Valentines:
            eve = "Valentine's Day is tomorrow!";
            break;
        case Occasion::StPatricks:
            eve = "St. Patrick's Day is tomorrow!";
            break;
        case Occasion::Easter:
            eve = "Easter is tomorrow! Hop, hop.";
            break;
        case Occasion::IndependenceDay:
            eve = "The Fourth is tomorrow! Fireworks!";
            break;
        case Occasion::Halloween:
            eve = "Halloween is tomorrow! Got a costume?";
            break;
        case Occasion::Thanksgiving:
            eve = "Thanksgiving is tomorrow!";
            break;
        case Occasion::WinterHolidays:
            eve = "One more sleep until the holidays!";
            break;
        case Occasion::HatchDay:
            eve = "Tomorrow's my hatch day!";
            break;
        case Occasion::Birthday:
            eve = "Isn't your birthday tomorrow?";
            break;
        case Occasion::None:
            break;
        }
        std::snprintf(out, size, "%s", eve);
        return;
    }
    if (days < 0) {
        const char *until = "";
        switch (occasion) {
        case Occasion::NewYear:
            until = "until the new year!";
            break;
        case Occasion::Valentines:
            until = "until Valentine's Day!";
            break;
        case Occasion::StPatricks:
            until = "until St. Patrick's Day!";
            break;
        case Occasion::Easter:
            until = "until Easter!";
            break;
        case Occasion::IndependenceDay:
            until = "until the Fourth!";
            break;
        case Occasion::Halloween:
            until = "until Halloween. Boo!";
            break;
        case Occasion::Thanksgiving:
            until = "until Thanksgiving!";
            break;
        case Occasion::WinterHolidays:
            until = "until the holidays!";
            break;
        case Occasion::HatchDay:
            until = "until my hatch day!";
            break;
        case Occasion::Birthday:
            until = "until your birthday!";
            break;
        case Occasion::None:
            break;
        }
        std::snprintf(out, size, "%d more sleeps %s", -days, until);
        return;
    }
    const char *after = "";
    switch (occasion) {
    case Occasion::NewYear:
        after = "A whole new year together. Yay!";
        break;
    case Occasion::Valentines:
        after = "Still feeling the love from yesterday.";
        break;
    case Occasion::StPatricks:
        after = "I'm still feeling lucky.";
        break;
    case Occasion::Easter:
        after = "I found one more egg!";
        break;
    case Occasion::IndependenceDay:
        after = "My ears are still ringing from the fireworks.";
        break;
    case Occasion::Halloween:
        after = "That was a fun Halloween!";
        break;
    case Occasion::Thanksgiving:
        after = "Still thankful for you.";
        break;
    case Occasion::WinterHolidays:
        after = "Cozy days. I love this time of year.";
        break;
    case Occasion::HatchDay:
        after = "Thanks for celebrating my hatch day!";
        break;
    case Occasion::Birthday:
        after = "Happy belated birthday!";
        break;
    case Occasion::None:
        break;
    }
    std::snprintf(out, size, "%s", after);
}

const char *occasion_tickle_line(Occasion occasion, uint32_t tickles)
{
    const bool second = tickles % 2 == 0;
    switch (occasion) {
    case Occasion::NewYear:
        return second ? "A new year of tickles? Yes please!" : "Hee! Happy new year to you too!";
    case Occasion::Valentines:
        return second ? "Hee! Is this a valentine?" : "Aww, that tickles my heart!";
    case Occasion::StPatricks:
        return second ? "Lucky me, a tickle!" : "Hee! Is that a four-leaf clover?";
    case Occasion::Easter:
        return second ? "Hop, hop, hee hee!" : "Hee! Careful, I'm hiding eggs!";
    case Occasion::IndependenceDay:
        return second ? "Boom! That tickles!" : "Hee! Like fireworks in my tummy!";
    case Occasion::Halloween:
        return second ? "Boo! Hee hee, got you back." : "Eek! You found my tickle spot!";
    case Occasion::Thanksgiving:
        return second ? "Gobble, gobble, hee hee!" : "Hee! I'm thankful for tickles!";
    case Occasion::WinterHolidays:
        return second ? "Hee! Snowflakes tickle too!" : "Eep! Your hands are cold!";
    case Occasion::HatchDay:
        return second ? "Best present ever!" : "Hee! A hatch day tickle!";
    case Occasion::Birthday:
        return second ? "Birthday tickles for you!" : "Hee! It's your day, not mine!";
    case Occasion::None:
        break;
    }
    return "";
}

namespace {

// Original little tunes, high enough for the piezo (about 1.3 to 3.2 kHz).
constexpr uint16_t kE6 = 1319, kFs6 = 1480, kG6 = 1568, kGs6 = 1661, kA6 = 1760, kB6 = 1976;
constexpr uint16_t kC7 = 2093, kD7 = 2349, kE7 = 2637, kG7 = 3136;

constexpr Note kPartyTune[] = {{kC7, 120}, {kE7, 120}, {kG7, 120}, {0, 60}, {kE7, 120}, {kG7, 360}};
constexpr Note kNewYearTune[] = {{kC7, 60}, {0, 240}, {kC7, 60}, {0, 240}, {kC7, 60}, {0, 240},
                                 {kG6, 100}, {kC7, 100}, {kE7, 100}, {kG7, 420}};
constexpr Note kValentinesTune[] = {{kE7, 200}, {kC7, 200}, {kE7, 200}, {kG7, 500}};
constexpr Note kStPatricksTune[] = {{kD7, 110}, {kB6, 110}, {kG6, 110}, {kB6, 110},
                                    {kD7, 110}, {kG7, 110}, {kD7, 110}, {kB6, 330}};
constexpr Note kEasterTune[] = {{kC7, 90}, {0, 60}, {kE7, 90}, {0, 60}, {kG7, 90}, {0, 60},
                                {kE7, 90}, {0, 60}, {kC7, 300}};
constexpr Note kFourthTune[] = {{kC7, 120}, {kC7, 120}, {kG7, 240}, {kE7, 120}, {kC7, 120}, {kG7, 480}};
constexpr Note kHalloweenTune[] = {{kA6, 250}, {kGs6, 250}, {kG6, 250}, {kFs6, 250}, {0, 120}, {kE6, 150},
                                   {0, 80}, {kE7, 450}};
constexpr Note kThanksgivingTune[] = {{kC7, 180}, {kD7, 180}, {kE7, 180}, {kG7, 180}, {kE7, 180}, {kC7, 450}};
constexpr Note kWinterTune[] = {{kG7, 100}, {kE7, 100}, {kC7, 100}, {kG7, 100}, {kE7, 100},
                                {kC7, 100}, {0, 80}, {kD7, 120}, {kG7, 450}};

template <size_t N>
size_t tune(const Note (&notes)[N], const Note **out)
{
    static_assert(N <= kMaxTuneNotes, "a tune has at most kMaxTuneNotes notes");
    *out = notes;
    return N;
}

}  // namespace

size_t occasion_tune(Occasion occasion, const Note **notes)
{
    switch (occasion) {
    case Occasion::NewYear:
        return tune(kNewYearTune, notes);
    case Occasion::HatchDay:
    case Occasion::Birthday:
        return tune(kPartyTune, notes);
    case Occasion::Valentines:
        return tune(kValentinesTune, notes);
    case Occasion::StPatricks:
        return tune(kStPatricksTune, notes);
    case Occasion::Easter:
        return tune(kEasterTune, notes);
    case Occasion::IndependenceDay:
        return tune(kFourthTune, notes);
    case Occasion::Halloween:
        return tune(kHalloweenTune, notes);
    case Occasion::Thanksgiving:
        return tune(kThanksgivingTune, notes);
    case Occasion::WinterHolidays:
        return tune(kWinterTune, notes);
    case Occasion::None:
        break;
    }
    *notes = nullptr;
    return 0;
}

MonthDay easter(int year)
{
    const int a = year % 19;
    const int b = year / 100;
    const int c = year % 100;
    const int d = b / 4;
    const int e = b % 4;
    const int f = (b + 8) / 25;
    const int g = (b - f + 1) / 3;
    const int h = (19 * a + b - d - g + 15) % 30;
    const int i = c / 4;
    const int k = c % 4;
    const int l = (32 + 2 * e + 2 * i - h - k) % 7;
    const int m = (a + 11 * h + 22 * l) / 451;
    const int month = (h + l - 7 * m + 114) / 31;
    const int day = (h + l - 7 * m + 114) % 31 + 1;
    return {month, day};
}

int thanksgiving_day(int year)
{
    // Weekday of November 1 (0 = Thursday, counting from the epoch's Thursday).
    const int64_t first = day_number(year, 11, 1);
    const int weekday_from_thursday = static_cast<int>(((first % 7) + 7) % 7);  // 1970-01-01 was a Thursday
    const int first_thursday = 1 + (7 - weekday_from_thursday) % 7;
    return first_thursday + 21;
}

int days_in_month(int month)
{
    constexpr int kDays[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return month >= 1 && month <= 12 ? kDays[month - 1] : 0;
}

}  // namespace pip::pet
