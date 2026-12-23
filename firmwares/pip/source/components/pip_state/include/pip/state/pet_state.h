#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Pip's durable state and its JSON form (docs/ARCHITECTURE_PLAN.md §3.5, §3.11).
// Host-buildable; uses cJSON (bundled with ESP-IDF).
namespace pip::state {

inline constexpr int kPetStateVersion = 3;
inline constexpr size_t kMaxNameLength = 32;
inline constexpr int kMoodMax = 100;

struct PetState {
    uint32_t seq = 0;      // increases with every save; loading prefers the highest valid copy
    std::string name = "Pip";
    uint32_t seed = 0;     // personality and phrase choice; 0 until assigned at hatch
    int64_t hatched_at = 0;  // epoch seconds, 0 when the clock was unknown
    int64_t last_seen = 0;   // epoch seconds of the last save with a known clock
    uint32_t boots = 0;
    uint32_t tickles = 0;
    int cheer = 70;   // 0-100
    int energy = 70;  // 0-100
    uint32_t focus_sessions = 0;  // completed work sessions
    uint32_t focus_minutes = 0;   // completed work minutes
    uint32_t networks_met = 0;    // Wi-Fi networks new to Pip, from surveys and listening (v3)
    uint32_t tune_day = 0;        // the local day (yyyymmdd) Pip last played a holiday tune; optional, 0 never
};

std::string to_json(const PetState &state);

// Parses and validates one stored copy. Returns false for malformed or
// truncated JSON, an unknown version, or missing or out-of-range fields.
// Unknown extra fields are ignored. Version 1 copies are migrated: fields that
// didn't exist yet take their defaults (seed stays 0 for the caller to assign).
bool from_json(const std::string &json, PetState &state);

// Picks, from several stored copies of the same record (some may be empty or
// damaged), the valid one with the highest seq. Returns its index, or -1 when
// no copy is valid; `state` is only changed on success.
int load_newest(const std::vector<std::string> &copies, PetState &state);

}  // namespace pip::state
