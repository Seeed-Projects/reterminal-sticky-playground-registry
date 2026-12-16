#include "pip/state/zone.h"

#include <cstdio>
#include <cstring>

namespace pip::state {
namespace {

bool is_alpha(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

// A zone's name: three or more letters, or <...> holding letters, digits, +
// and -. Only its form matters; Pip never shows it.
bool parse_name(const char *&p)
{
    if (*p == '<') {
        int length = 0;
        while (is_alpha(p[1 + length]) || is_digit(p[1 + length]) || p[1 + length] == '+' || p[1 + length] == '-') {
            ++length;
        }
        if (p[1 + length] != '>' || length < 3) {
            return false;
        }
        p += length + 2;
        return true;
    }
    int length = 0;
    while (is_alpha(p[length])) {
        ++length;
    }
    if (length < 3) {
        return false;
    }
    p += length;
    return true;
}

// One to three digits, then nothing more that's a digit.
bool parse_digits(const char *&p, int &out)
{
    if (!is_digit(*p)) {
        return false;
    }
    int value = 0;
    for (int i = 0; i < 3 && is_digit(*p); ++i) {
        value = value * 10 + (*p++ - '0');
    }
    out = value;
    return !is_digit(*p);
}

// [+-]hh[:mm[:ss]], hours up to max_hours, in seconds.
bool parse_time(const char *&p, int max_hours, int32_t &out)
{
    int sign = 1;
    if (*p == '+' || *p == '-') {
        sign = *p == '-' ? -1 : 1;
        ++p;
    }
    int parts[3] = {0, 0, 0};
    if (!parse_digits(p, parts[0])) {
        return false;
    }
    for (int i = 1; i < 3 && *p == ':'; ++i) {
        ++p;
        if (!parse_digits(p, parts[i])) {
            return false;
        }
    }
    if (parts[0] > max_hours || parts[1] > 59 || parts[2] > 59) {
        return false;
    }
    out = sign * (parts[0] * 3600 + parts[1] * 60 + parts[2]);
    return true;
}

bool parse_field(const char *&p, int low, int high, int &out)
{
    return parse_digits(p, out) && out >= low && out <= high;
}

bool expect(const char *&p, char c)
{
    if (*p != c) {
        return false;
    }
    ++p;
    return true;
}

// Mm.w.d[/time]
bool parse_date(const char *&p, ZoneDate &out)
{
    ZoneDate date;
    if (!expect(p, 'M') || !parse_field(p, 1, 12, date.month) || !expect(p, '.') ||
        !parse_field(p, 1, 5, date.week) || !expect(p, '.') || !parse_field(p, 0, 6, date.weekday)) {
        return false;
    }
    if (*p == '/' && !parse_time(++p, 167, date.time_s)) {
        return false;
    }
    out = date;
    return true;
}

int64_t days_of(int year, int month, int day)
{
    return to_epoch({year, month, day, 0, 0, 0}) / 86400;
}

// The instant (UTC) a DST date falls on in `year`, given the offset in force before it.
int64_t date_utc(int year, const ZoneDate &date, int32_t offset_s)
{
    const int64_t first = days_of(year, date.month, 1);
    const int first_weekday = static_cast<int>(((first + 4) % 7 + 7) % 7);  // 1970-01-01 was a Thursday
    const int64_t next_month = date.month == 12 ? days_of(year + 1, 1, 1) : days_of(year, date.month + 1, 1);
    const int length = static_cast<int>(next_month - first);
    int day = 1 + (date.weekday - first_weekday + 7) % 7 + (date.week - 1) * 7;
    while (day > length) {
        day -= 7;  // week 5: the last such day
    }
    return (first + day - 1) * 86400 + date.time_s - offset_s;
}

}  // namespace

bool parse_zone(const char *rule, Zone &out)
{
    if (rule == nullptr || strnlen(rule, 64) > 63) {
        return false;
    }
    const char *p = rule;
    Zone zone;
    int32_t west = 0;
    if (!parse_name(p) || !parse_time(p, 24, west)) {
        return false;
    }
    zone.std_offset_s = -west;
    if (*p == '\0') {
        out = zone;
        return true;
    }
    if (!parse_name(p)) {
        return false;
    }
    zone.has_dst = true;
    zone.dst_offset_s = zone.std_offset_s + 3600;
    if (*p != ',') {
        if (!parse_time(p, 24, west)) {
            return false;
        }
        zone.dst_offset_s = -west;
    }
    // POSIX leaves DST without dates to the implementation: refuse it.
    if (!expect(p, ',') || !parse_date(p, zone.start) || !expect(p, ',') || !parse_date(p, zone.end) || *p != '\0') {
        return false;
    }
    out = zone;
    return true;
}

Zone fixed_zone(int32_t offset_s)
{
    Zone zone;
    zone.std_offset_s = offset_s;
    return zone;
}

int32_t offset_at(const Zone &zone, int64_t utc)
{
    if (!zone.has_dst) {
        return zone.std_offset_s;
    }
    const int year = from_epoch(utc + zone.std_offset_s).year;
    const int64_t start = date_utc(year, zone.start, zone.std_offset_s);
    const int64_t end = date_utc(year, zone.end, zone.dst_offset_s);
    // Northern zones save daylight from spring to autumn; southern ones across the new year.
    const bool daylight = start < end ? utc >= start && utc < end : utc >= start || utc < end;
    return daylight ? zone.dst_offset_s : zone.std_offset_s;
}

CivilTime to_local(const Zone &zone, int64_t utc)
{
    return from_epoch(utc + offset_at(zone, utc));
}

void format_clock(const CivilTime &time, bool twelve_hour, char *out, size_t size)
{
    if (twelve_hour) {
        const int hour = time.hour % 12 == 0 ? 12 : time.hour % 12;
        std::snprintf(out, size, "%d:%02d %s", hour, time.minute, time.hour < 12 ? "am" : "pm");
    } else {
        std::snprintf(out, size, "%02d:%02d", time.hour, time.minute);
    }
}

void format_hour(int hour, bool twelve_hour, char *out, size_t size)
{
    if (twelve_hour) {
        std::snprintf(out, size, "%d %s", hour % 12 == 0 ? 12 : hour % 12, hour < 12 ? "am" : "pm");
    } else {
        std::snprintf(out, size, "%02d:00", hour);
    }
}

void format_offset(int32_t offset_s, char *out, size_t size)
{
    if (offset_s == 0) {
        std::snprintf(out, size, "UTC");
        return;
    }
    const int32_t magnitude = offset_s < 0 ? -offset_s : offset_s;
    const char sign = offset_s < 0 ? '-' : '+';
    if (magnitude % 3600 != 0) {
        std::snprintf(out, size, "UTC%c%d:%02d", sign, static_cast<int>(magnitude / 3600),
                      static_cast<int>(magnitude % 3600 / 60));
    } else {
        std::snprintf(out, size, "UTC%c%d", sign, static_cast<int>(magnitude / 3600));
    }
}

}  // namespace pip::state
