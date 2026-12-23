#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// Environment (docs/ARCHITECTURE_PLAN.md §4.6): the indoor reading from the
// SHT40 and the outdoor weather from Open-Meteo (free for non-commercial use;
// its data is CC BY 4.0, so screens credit it). Host-buildable; uses cJSON.
namespace pip::env {

inline constexpr int kDays = 3;
inline constexpr int64_t kStaleS = 60 * 60;  // refresh weather older than this when the tool opens

enum class Units : uint8_t { Celsius, Fahrenheit };

struct Indoor {
    bool valid = false;
    float celsius = 0;
    float humidity = 0;  // percent
};

struct Day {
    int year = 0;
    int month = 0;
    int day = 0;
    int code = -1;  // WMO weather code; -1 when unknown
    float max = 0;
    float min = 0;
    int rain_chance = -1;  // percent; -1 when unknown
};

struct Weather {
    bool valid = false;
    int64_t as_of = 0;         // epoch seconds when it was fetched
    int32_t utc_offset_s = 0;  // the place's offset from UTC (Open-Meteo, timezone=auto)
    Units units = Units::Celsius;  // of the temperatures; wind is km/h or mph to match
    float temperature = 0;
    int humidity = -1;  // percent; -1 when unknown
    int code = -1;
    float wind = 0;
    Day days[kDays];
    int day_count = 0;
};

struct Place {
    std::string label;  // "Springfield, Illinois, United States"
    double latitude = 0;
    double longitude = 0;
};

// The request for a place's current weather and the next kDays days.
std::string forecast_url(double latitude, double longitude, Units units);
// The search for a place by name or postal code (the first match).
std::string place_search_url(const std::string &query);

// An Open-Meteo forecast reply. False for anything malformed or missing.
bool parse_forecast(const std::string &json, Units units, int64_t now, Weather &out);
// An Open-Meteo place search reply: its first result. False when none.
bool parse_place(const std::string &json, Place &out);

// Pip's own cache of the last forecast.
std::string to_json(const Weather &weather);
bool from_json(const std::string &json, Weather &out);

// "Partly cloudy" for a WMO weather code; "" when unknown.
const char *describe(int code);
// A short word on indoor comfort, e.g. "Comfortable" or "A bit dry".
const char *comfort(const Indoor &indoor);
float to_units(float celsius, Units units);

}  // namespace pip::env
