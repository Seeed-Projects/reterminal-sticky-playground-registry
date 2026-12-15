#pragma once

#include <cstdint>

// How much battery Pip has, and what that allows (docs/ARCHITECTURE_PLAN.md
// §3.6). Host-buildable.
//
// - Low: no radio work. Listening, the phone page, setup and BLE stop, nothing
//   new starts, and the sleep pictures stop changing on timer wakes.
// - Critical: Pip saves everything, draws a "please charge me" sleep screen
//   and sleeps with no timer wakes, waking only for a button.
// - External power (USB) lifts both: the battery charges, and USB carries the
//   load.
//
// A full discharge (2026-11-17, docs/PHASE1_LOG.md) showed the gauge's
// percent tracks to the end. At ~80 mA, 15% left 102 minutes and 5% left 26,
// and 3,450 mV came at about 7%, so the voltage floor backs up the critical
// level a little early.
namespace pip::state {

enum class BatteryLevel : uint8_t {
    Unknown,   // no reading yet; treated like Ok
    Ok,
    Low,
    Critical,
};

const char *battery_level_name(BatteryLevel level);

inline constexpr int kBatteryLowPercent = 15;          // at or below: Low
inline constexpr int kBatteryCriticalPercent = 5;      // at or below: Critical
inline constexpr int kBatteryCriticalMillivolts = 3450;  // below, with a reading: Critical
// Climbing back out takes this many points above a threshold, so a reading
// that wobbles across it doesn't flip Pip's radio on and off.
inline constexpr int kBatteryRecoverPoints = 3;

struct BatteryReading {
    int percent = -1;     // state of charge 0-100; -1 when the gauge couldn't be read
    int millivolts = 0;   // 0 when unknown
    bool external = false;  // USB power is in
};

// The level after `reading`, given the level before it.
BatteryLevel next_battery_level(BatteryLevel previous, const BatteryReading &reading);

// Whether radio work (Wi-Fi or BLE) may run at this level.
inline bool radio_allowed(BatteryLevel level)
{
    return level == BatteryLevel::Unknown || level == BatteryLevel::Ok;
}

// Radio work Pip starts by itself (the boot clock sync, sending voice notes)
// asks for more charge on battery than the Low level allows. On USB the
// charge doesn't matter: after a flat battery, which loses the RTC's time,
// plugging in lets the clock sync at once.
inline constexpr int kBatteryBackgroundPercent = 20;
bool background_radio_allowed(BatteryLevel level, const BatteryReading &reading);

}  // namespace pip::state
