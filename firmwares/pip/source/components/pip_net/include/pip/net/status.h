#pragma once

#include <cstdint>

// The network service's state, as plain data with no ESP-IDF dependency: the
// UI (pip_ui, also built on the host) reads exactly this struct, so nothing is
// copied field by field (a forgotten field once hid the weather; see
// docs/PHASE3_LOG.md, increment 3).
namespace pip::net {

enum class Activity : uint8_t { Off, Syncing, Setup, Portal, Surveying, Checking, Transcribing, Listening };
inline constexpr int kMaxNetworks = 4;  // saved Wi-Fi networks

struct Status {
    uint32_t revision = 0;   // changes whenever anything below does
    bool ready = false;      // the encrypted storage is open
    bool wifi_saved = false;  // at least one network
    // The saved networks' names by slot ("" for a free slot), for Settings on
    // Pip's own screen only.
    char networks[kMaxNetworks][33] = {};
    bool key_set = false;
    char key_hint[12] = "";  // "…abcd"
    // Transcription (plan §4.1): the service voice notes go to, as Pip's own
    // screen names it ("192.168.1.10:8178" or "OpenAI"; "" when none), and
    // the last attempt's outcome.
    char voice_service[48] = "";
    char voice_line[80] = "";
    int64_t synced_at = 0;   // the last SNTP sync, epoch seconds; 0 when never
    Activity activity = Activity::Off;
    char result[80] = "";    // the last job's outcome, for Settings
    // While the setup hotspot runs. Shown only on Pip's own screen.
    char hotspot[12] = "";
    char passphrase[16] = "";
    char pin[8] = "";
    char setup_line[96] = "";  // what setup is waiting for or doing
    // The phone page (activity Portal): Pip's address on the home network,
    // empty while it joins, and the last outcome. Its PIN is in `pin`.
    char address[24] = "";
    char portal_line[80] = "";
    // Weather: the place chosen on the phone page ("" when none), its units,
    // and the last fetch's problem ("" after a success).
    char place[64] = "";
    bool fahrenheit = false;
    char weather_line[80] = "";
    // Local time, set from the phone page: the browser's zone name to show
    // ("" when none), the POSIX rule Pip computes with, and the phone's clock
    // style.
    char zone_name[48] = "";
    char zone_rule[64] = "";
    bool twelve_hour = false;
    // The user's birthday, set from the phone page, for Pip's party hat
    // (plan §3.11): month 1-12 and day, or 0 when not given. Never logged.
    int birthday_month = 0;
    int birthday_day = 0;
    // A firmware upload from the phone page: percent received (-1 when none)
    // and the version arriving.
    int8_t update_percent = -1;
    char update_version[32] = "";
};

}  // namespace pip::net
