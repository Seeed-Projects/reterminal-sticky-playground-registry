#pragma once

// The settings a backup carries: the weather place and units, the time zone
// and the user's birthday (plan §3.11). Plain data with no ESP-IDF dependency (pip_backup, built on the host,
// reads it). The Wi-Fi details and the transcription key are never part of
// it (plan §3.15: secrets never leave Pip through the phone page).
namespace pip::net {

struct Settings {
    char place[64] = "";  // "" when none is set
    double latitude = 0;
    double longitude = 0;
    bool fahrenheit = false;
    char zone_name[48] = "";  // "" when none is set
    char zone_rule[64] = "";
    bool twelve_hour = false;
    int birthday_month = 0;  // 0 when none is set
    int birthday_day = 0;
};

}  // namespace pip::net
