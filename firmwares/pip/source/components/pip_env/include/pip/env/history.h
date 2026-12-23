#pragma once

#include <cstdint>
#include <string>

#include "pip/env/weather.h"

// The indoor history (docs/ARCHITECTURE_PLAN.md §4.6): one SHT40 reading per
// half hour for the past day. Pip records while awake and, from short timer
// wakes, while asleep. Plain data with no constructor, so main can keep it in
// RTC memory through deep sleep. `newest == 0` means empty, whatever the
// arrays hold.
namespace pip::env {

struct History {
    static constexpr int kSlots = 48;
    static constexpr int64_t kSlotS = 30 * 60;
    static constexpr uint8_t kNone = 0xFF;  // the humidity of a half hour without a reading

    int64_t newest;            // the newest half hour kept (epoch / kSlotS); 0 when empty
    int16_t tenths[kSlots];    // °C × 10, at slot % kSlots
    uint8_t humidity[kSlots];  // percent, or kNone
};

void clear(History &history);
int64_t slot_of(int64_t epoch);
// Seconds from `epoch` until the next half hour begins.
int64_t seconds_to_next_slot(int64_t epoch);

// Records a reading taken at `epoch` (UTC seconds). Each half hour keeps its
// first reading; one older than the day kept is dropped. True when recorded.
bool record(History &history, int64_t epoch, const Indoor &reading);
// Whether the half hour holding `epoch` has no reading yet.
bool wants_reading(const History &history, int64_t epoch);
// The reading for half hour `slot`, if there is one.
bool reading_at(const History &history, int64_t slot, Indoor &out);

// The file copy, oldest half hour first: {"v":1,"newest":N,"t":[...],"h":[...]}.
std::string to_json(const History &history);
bool from_json(const std::string &json, History &out);

}  // namespace pip::env
