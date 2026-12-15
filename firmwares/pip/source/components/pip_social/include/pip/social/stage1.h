#pragma once

#include <cstddef>
#include <cstdint>

// Stage 1 "Pip meets Pip" BLE payload (docs/ARCHITECTURE_PLAN.md §4.2).
//
// The advertisement (legacy, 31 bytes, exactly full) carries the Flags AD
// and Pip's service data: AD type 0x21 (service data, 128-bit UUID) under
// Pip's own GATT service UUID, then a 10-byte payload: version, pip_id (8,
// LE), flags. No company ID: 0xFFFF is for tests only, and Pip has no SIG
// assigned one (the release layout, 2026-12-15). The scan response carries
// the name and the service UUID.
//
// The 15-byte profile (the GATT profile characteristic and the hello) is
//   'P','i', version, pip_id (8, LE), appearance seed (2, LE), mood, flags
// Host-buildable: no BLE headers here, only bytes.
namespace pip::social {

inline constexpr uint8_t kStage1Version = 2;  // 2: the service data advertisement (1 used 0xFFFF)
inline constexpr uint8_t kMagic0 = 'P';
inline constexpr uint8_t kMagic1 = 'i';
inline constexpr size_t kProfileBytes = 15;
inline constexpr size_t kAdvertPayloadBytes = 10;  // version, pip_id, flags

// Pip's 128-bit UUIDs, little-endian as they go on air and as NimBLE stores
// them: 7f1c1a00-5b2e-4b8e-9c55-50495046355a (the service), ...01 (the
// profile characteristic) and ...02 (hello).
inline constexpr uint8_t kServiceUuid[16] = {0x5a, 0x35, 0x46, 0x50, 0x49, 0x50, 0x55, 0x9c,
                                             0x8e, 0x4b, 0x2e, 0x5b, 0x00, 0x1a, 0x1c, 0x7f};
inline constexpr uint8_t kProfileUuid[16] = {0x5a, 0x35, 0x46, 0x50, 0x49, 0x50, 0x55, 0x9c,
                                             0x8e, 0x4b, 0x2e, 0x5b, 0x01, 0x1a, 0x1c, 0x7f};
inline constexpr uint8_t kHelloUuid[16] = {0x5a, 0x35, 0x46, 0x50, 0x49, 0x50, 0x55, 0x9c,
                                           0x8e, 0x4b, 0x2e, 0x5b, 0x02, 0x1a, 0x1c, 0x7f};

// Profile flags.
enum Flag : uint8_t {
    kFlagDiscoverable = 0x01,  // advertising on purpose (opt-in)
    kFlagOpenToMeet = 0x02,    // willing to do the mutual exchange (Stage 1 part 2)
};

struct Profile {
    uint8_t version = kStage1Version;
    uint64_t pip_id = 0;         // 64-bit random identity, resettable
    uint16_t appearance_seed = 0;
    uint8_t mood = 0;
    uint8_t flags = 0;
};

// Serialise the 15-byte on-air profile. Returns kProfileBytes.
size_t build_profile(const Profile &profile, uint8_t out[kProfileBytes]);

// Parse a 15-byte profile (must start with the 'P','i' magic). false if it is
// too short or the magic is wrong.
bool parse_profile(const uint8_t *data, size_t length, Profile &out);

// The advertisement's payload: version, pip_id (LE), flags. Parsing takes
// version 2 or later (a later version may only add bytes after these).
size_t build_service_data(const Profile &profile, uint8_t out[kAdvertPayloadBytes]);
bool parse_service_data(const uint8_t *data, size_t length, Profile &out);

// Whole-advertisement helpers. The device copies these into NimBLE's buffers.
// build_adv_data writes the Flags AD then Pip's service data AD: 31 bytes.
// build_scan_response writes the complete local name, then the 128-bit
// service UUID; returns the bytes used.
size_t build_adv_data(const Profile &profile, uint8_t out[31]);
size_t build_scan_response(const char *name, uint8_t out[31]);

// Walk a received advertisement's AD structures, find service data under
// Pip's service UUID and parse it (pip_id and flags; mood and seed stay 0).
// Works on a raw ADV payload (NimBLE's ble_gap_disc_desc data). false if
// there is none.
bool parse_advert(const uint8_t *adv, size_t length, Profile &out);

// Also pull the local name (AD type 0x08 or 0x09) if present; name_out must
// hold at least name_cap bytes and is always null-terminated. Returns the name
// length written (0 if none).
size_t advert_name(const uint8_t *adv, size_t length, char *name_out, size_t name_cap);

// A short, stable, human label for an id, e.g. "Pip-3F9A". out needs >= 9 bytes.
void short_label(uint64_t pip_id, char *out, size_t cap);

}  // namespace pip::social
