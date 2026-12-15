#include "pip/state/clock.h"

namespace pip::state {
namespace {

// Howard Hinnant's days_from_civil / civil_from_days algorithms.
int64_t days_from_civil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

}  // namespace

int64_t to_epoch(const CivilTime &time)
{
    const int64_t days = days_from_civil(time.year, static_cast<unsigned>(time.month), static_cast<unsigned>(time.day));
    return days * 86400 + time.hour * 3600 + time.minute * 60 + time.second;
}

CivilTime from_epoch(int64_t epoch)
{
    int64_t days = epoch / 86400;
    int64_t seconds = epoch % 86400;
    if (seconds < 0) {
        seconds += 86400;
        --days;
    }
    const int64_t z = days + 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    CivilTime time;
    time.year = static_cast<int>(static_cast<int64_t>(yoe) + era * 400 + (m <= 2));
    time.month = static_cast<int>(m);
    time.day = static_cast<int>(d);
    time.hour = static_cast<int>(seconds / 3600);
    time.minute = static_cast<int>(seconds % 3600 / 60);
    time.second = static_cast<int>(seconds % 60);
    return time;
}

}  // namespace pip::state
