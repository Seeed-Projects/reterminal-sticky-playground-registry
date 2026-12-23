#pragma once

#include <cstddef>
#include <cstdint>

// Pwnagotchi advertisements (docs/ARCHITECTURE_PLAN.md §4.2: stage 2, and the
// frame builder for the stage 3 experiment). Written from the format in
// pwngrid's source (wifi/ and mesh/; v1.10.3 and jayofelony's fork v1.11.6
// send the same frames). pwngrid is GPLv3; no code is taken from it.
//   - An 802.11 beacon to the broadcast address, transmitted from the fixed
//     address de:ad:be:ef:de:ad, with the sender's random session ID as the BSSID.
//   - A JSON object split across information elements with ID 222, up to 255
//     bytes each, joined in frame order. pwngrid sends one every 300 ms.
//   - IE 223 marks a gzip payload and IE 226 a multi-frame stream; pwngrid's
//     advertisements use neither.
// pwngrid only accepts a peer whose "identity" is 64 hex digits (its key's
// SHA-256 fingerprint). Pwnagotchi fills name, version, face, pwnd_run,
// pwnd_tot, uptime, epoch and policy; pwngrid adds session_id, grid_version and
// timestamp.
// Frames are 802.11 MAC frames without the FCS (ESP-IDF's promiscuous payload
// with the last 4 bytes of sig_len dropped). Host-buildable.
namespace pip::social::pwn {

inline constexpr uint8_t kSignatureAddr[6] = {0xde, 0xad, 0xbe, 0xef, 0xde, 0xad};
// Payloads above this are rejected. A stock advertisement is about 700 bytes.
inline constexpr size_t kMaxPayload = 1536;

enum class Result : uint8_t {
    Ok,
    NotAdvert,   // not a broadcast beacon from kSignatureAddr
    Malformed,   // too short, or an element runs past the end
    NoPayload,   // no IE 222
    Compressed,  // gzip payload (IE 223): not supported
    Stream,      // part of a multi-frame stream (IE 226)
    TooLarge,    // payload over kMaxPayload
    BadJson,     // the payload isn't a JSON object
    NoIdentity,  // "identity" missing or not 64 hex digits; pwngrid drops these too
};
const char *result_name(Result result);

// Cheap enough for the promiscuous-mode callback: checks the frame type and
// the first two addresses only.
bool is_candidate(const uint8_t *frame, size_t length);

struct Advert {
    uint8_t session_id[6] = {};  // the BSSID; pwngrid picks a new one each run
    char identity[65] = {};      // 64 lower-case hex digits
    // UTF-8, cut at a character boundary, control characters replaced by '?'.
    // Empty when missing.
    char name[33] = {};
    char face[49] = {};
    char version[17] = {};       // Pwnagotchi's
    char grid_version[17] = {};  // pwngrid's
    // -1 when missing, negative or not a whole number.
    int64_t pwnd_run = -1;   // handshakes this session
    int64_t pwnd_tot = -1;   // handshakes in total
    int64_t uptime_s = -1;
    int64_t epoch = -1;      // the agent's epoch counter, not a time
    int64_t timestamp = -1;  // the sender's Unix time
    size_t payload_bytes = 0;
    uint8_t chunks = 0;      // IE 222 elements
};

// Uses about kMaxPayload bytes of stack, and cJSON allocates while parsing:
// call it from a task, not the Wi-Fi callback.
Result decode(const uint8_t *frame, size_t length, Advert &out);

// Builds an advertisement the way pwngrid does (uncompressed, no FCS). Returns
// the frame length, or 0 if json is empty, over kMaxPayload or doesn't fit.
size_t build(const uint8_t session_id[6], const char *json, size_t json_length, uint8_t *out, size_t capacity);

// A stable 64-bit key for a Pwnagotchi's 64-hex-digit identity, so the shared
// encounter journal (pip/social/encounters.h) can merge sightings by peer. The
// identity itself (the full key fingerprint) stays inside pip_net; only this
// hash and the name cross into the journal. FNV-1a over the 64 hex characters,
// which decode() has already lower-cased, so it is case-stable.
uint64_t identity_id(const char identity[65]);

}  // namespace pip::social::pwn
