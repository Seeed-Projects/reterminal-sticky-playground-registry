#pragma once

#include <cstddef>
#include <cstdint>

#include "pip/state/clock.h"

// Local time. Pip's clock holds UTC; a zone turns it into the time people
// read. Zones come as POSIX TZ rules, which the phone page works out from the
// browser's own zone ("STD+5DST+4,M3.2.0/2,M11.1.0/2"), or as a fixed offset
// from the weather place. Only the Mm.w.d form of the DST dates is accepted.
namespace pip::state {

// When daylight saving starts or ends: day `weekday` (0 = Sunday) of week
// `week` (1-4, or 5 for the last) of `month`, at `time_s` local time.
struct ZoneDate {
    int month = 0;
    int week = 0;
    int weekday = 0;
    int32_t time_s = 2 * 3600;
};

struct Zone {
    int32_t std_offset_s = 0;  // seconds east of UTC (POSIX writes these the other way round)
    bool has_dst = false;
    int32_t dst_offset_s = 0;
    ZoneDate start;  // in standard time
    ZoneDate end;    // in daylight time
};

// Parses a POSIX TZ rule of at most 63 characters. False for anything else.
bool parse_zone(const char *rule, Zone &out);
Zone fixed_zone(int32_t offset_s);

// Seconds east of UTC at the instant `utc` (epoch seconds).
int32_t offset_at(const Zone &zone, int64_t utc);
CivilTime to_local(const Zone &zone, int64_t utc);

// "21:05", or "9:05 pm" on a 12-hour clock.
void format_clock(const CivilTime &time, bool twelve_hour, char *out, size_t size);
// "21:00" or "9 pm", for chart labels on the hour.
void format_hour(int hour, bool twelve_hour, char *out, size_t size);
// "UTC", "UTC+1", "UTC-5" or "UTC+5:30".
void format_offset(int32_t offset_s, char *out, size_t size);

}  // namespace pip::state
