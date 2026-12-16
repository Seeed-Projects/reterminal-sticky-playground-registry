#include "pip/state/battery.h"

namespace pip::state {

const char *battery_level_name(BatteryLevel level)
{
    switch (level) {
    case BatteryLevel::Unknown:
        return "unknown";
    case BatteryLevel::Ok:
        return "ok";
    case BatteryLevel::Low:
        return "low";
    case BatteryLevel::Critical:
        return "critical";
    }
    return "?";
}

BatteryLevel next_battery_level(BatteryLevel previous, const BatteryReading &reading)
{
    if (reading.external) {
        return BatteryLevel::Ok;  // charging, and USB carries the load
    }
    if (reading.percent < 0) {
        return previous;  // no reading: nothing new to go on
    }
    const bool low_voltage = reading.millivolts > 0 && reading.millivolts < kBatteryCriticalMillivolts;
    BatteryLevel level = BatteryLevel::Ok;
    if (reading.percent <= kBatteryCriticalPercent || low_voltage) {
        level = BatteryLevel::Critical;
    } else if (reading.percent <= kBatteryLowPercent) {
        level = BatteryLevel::Low;
    }
    // Climbing back out needs a margin above the threshold left behind.
    if (previous == BatteryLevel::Critical && level != BatteryLevel::Critical &&
        reading.percent <= kBatteryCriticalPercent + kBatteryRecoverPoints) {
        return BatteryLevel::Critical;
    }
    if ((previous == BatteryLevel::Low || previous == BatteryLevel::Critical) && level == BatteryLevel::Ok &&
        reading.percent <= kBatteryLowPercent + kBatteryRecoverPoints) {
        return BatteryLevel::Low;
    }
    return level;
}

bool background_radio_allowed(BatteryLevel level, const BatteryReading &reading)
{
    if (!radio_allowed(level)) {
        return false;
    }
    return reading.external || reading.percent < 0 || reading.percent >= kBatteryBackgroundPercent;
}

}  // namespace pip::state
