#pragma once

#include <cstddef>
#include <cstdint>

// The device side of Stage 1 "Pip meets Pip" (docs/ARCHITECTURE_PLAN.md §4.2):
// NimBLE advertising and scanning, built on the F5a spike. Device-only (needs
// the bt component); the payload codec it uses, pip/social/stage1.h, is
// host-buildable and unit-tested.
//
// Pip advertises its Stage 1 profile only when discoverable (opt-in). Scanning
// is windowed: a "look around" runs a short passive scan and gathers the Pip
// peers it heard. The BLE MAC is a fresh random-static address each boot
// (privacy); the stable social identity is the 64-bit pip_id in the payload,
// which the user can reset. Pip never transmits anything but its own profile,
// and no names, addresses or ids reach the log.
//
// The mutual exchange (Stage 1 part 2): after a look-around, a Pip that is
// Visible says hello to the Pips it heard advertising kFlagOpenToMeet, by
// connecting and writing its own profile to their hello characteristic; a Pip
// accepts hello only while Visible. Both then record the meeting as mutual.
// The addresses used for the connections never leave this file.
namespace pip::social::ble {

struct Config {
    uint64_t pip_id = 0;
    uint16_t appearance_seed = 0;
    uint8_t mood = 0;
    uint8_t flags = 0;
    const char *name = "Pip";
};

// One Pip heard during a scan window.
struct Sighting {
    uint64_t pip_id = 0;
    int8_t rssi = -128;
    char name[24] = {};  // empty in passive scanning (the name is in the scan response)
    bool mutual = false;  // this Pip said hello to it after the look-around
};

// A Pip that said hello to this one.
struct Greeting {
    uint64_t pip_id = 0;
    int8_t rssi = -128;
};

// Bring up NimBLE, register the GATT profile service and set the identity.
// Returns false if the host doesn't come up. Call once at startup.
bool start(const Config &config);
bool ready();

// Opt-in advertising. Updates the advertised mood/flags each call.
void set_discoverable(bool on, uint8_t mood, uint8_t flags);
bool discoverable();

// Refresh the advertised profile (e.g. mood changed) without toggling.
void set_profile(uint8_t mood, uint8_t flags);

// Replace the identity (new random pip_id / seed). Advertising, if on, restarts
// with the new profile. The caller persists the new values.
void set_identity(uint64_t pip_id, uint16_t appearance_seed);

// Windowed passive scan. start_scan begins one; it auto-stops after window_ms.
// scanning() reports whether a window is active. Sightings accumulate (merged
// by pip_id, strongest rssi kept) until drained.
void start_scan(uint32_t window_ms);
void stop_scan();
bool scanning();

// After a look-around: say hello to the Pips it heard that are open to meet
// (at most kMaxGreets), one at a time, in the background. Only while
// discoverable: saying hello shares this Pip's id. greeting() is true until
// it's done; take_sightings() then reports which ones it reached (mutual).
inline constexpr int kMaxGreets = 8;
void start_greeting();
bool greeting();

// The Pips that said hello to this one (while discoverable), drained; each id
// at most once until taken.
size_t take_greetings(Greeting *out, size_t max);

// Unique Pips heard in the current/last window.
uint32_t heard_count();
// Drain up to max gathered sightings into out; returns how many were written
// and clears them. Safe to call after scanning() returns false.
size_t take_sightings(Sighting *out, size_t max);

}  // namespace pip::social::ble
