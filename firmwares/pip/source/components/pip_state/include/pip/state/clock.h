#pragma once

#include <cstdint>

// Calendar time <-> seconds since 1970-01-01 (UTC, proleptic Gregorian).
namespace pip::state {

struct CivilTime {
    int year = 1970;
    int month = 1;  // 1-12
    int day = 1;    // 1-31
    int hour = 0;
    int minute = 0;
    int second = 0;
};

int64_t to_epoch(const CivilTime &time);
CivilTime from_epoch(int64_t epoch);

}  // namespace pip::state
