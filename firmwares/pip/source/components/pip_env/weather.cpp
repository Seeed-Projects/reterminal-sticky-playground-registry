#include "pip/env/weather.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

#include "cJSON.h"

namespace pip::env {
namespace {

constexpr char kForecastBase[] = "https://api.open-meteo.com/v1/forecast";
constexpr char kSearchBase[] = "https://geocoding-api.open-meteo.com/v1/search";

struct Json {
    cJSON *node;
    explicit Json(cJSON *n) : node(n) {}
    ~Json() { cJSON_Delete(node); }
    Json(const Json &) = delete;
    Json &operator=(const Json &) = delete;
};

bool number(const cJSON *object, const char *name, double &out)
{
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(object, name);
    if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble)) {
        return false;
    }
    out = value->valuedouble;
    return true;
}

// The i-th number of an array field, or false.
bool number_at(const cJSON *object, const char *name, int i, double &out)
{
    const cJSON *array = cJSON_GetObjectItemCaseSensitive(object, name);
    const cJSON *value = cJSON_IsArray(array) ? cJSON_GetArrayItem(array, i) : nullptr;
    if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble)) {
        return false;
    }
    out = value->valuedouble;
    return true;
}

bool plausible_temperature(double value)
{
    return value > -150 && value < 200;  // either unit
}

int code_or_unknown(double value)
{
    return value >= 0 && value <= 99 && value == std::floor(value) ? static_cast<int>(value) : -1;
}

void url_encode(const std::string &text, std::string &out)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    for (unsigned char c : text) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += kHex[c >> 4];
            out += kHex[c & 15];
        }
    }
}

}  // namespace

std::string forecast_url(double latitude, double longitude, Units units)
{
    char url[400];
    std::snprintf(url, sizeof(url),
                  "%s?latitude=%.4f&longitude=%.4f"
                  "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m"
                  "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max"
                  "&timezone=auto&forecast_days=%d%s",
                  kForecastBase, latitude, longitude, kDays,
                  units == Units::Fahrenheit ? "&temperature_unit=fahrenheit&wind_speed_unit=mph" : "");
    return url;
}

std::string place_search_url(const std::string &query)
{
    std::string url = kSearchBase;
    url += "?count=1&language=en&format=json&name=";
    url_encode(query, url);
    return url;
}

bool parse_forecast(const std::string &json, Units units, int64_t now, Weather &out)
{
    Json root(cJSON_ParseWithLength(json.data(), json.size()));
    const cJSON *current = cJSON_GetObjectItemCaseSensitive(root.node, "current");
    const cJSON *daily = cJSON_GetObjectItemCaseSensitive(root.node, "daily");
    if (!cJSON_IsObject(root.node) || !cJSON_IsObject(current) || !cJSON_IsObject(daily)) {
        return false;
    }
    Weather weather;
    double value = 0;
    if (!number(current, "temperature_2m", value) || !plausible_temperature(value)) {
        return false;
    }
    weather.temperature = static_cast<float>(value);
    if (number(current, "relative_humidity_2m", value) && value >= 0 && value <= 100) {
        weather.humidity = static_cast<int>(std::lround(value));
    }
    if (number(current, "weather_code", value)) {
        weather.code = code_or_unknown(value);
    }
    if (number(current, "wind_speed_10m", value) && value >= 0 && value < 500) {
        weather.wind = static_cast<float>(value);
    }
    if (number(root.node, "utc_offset_seconds", value) && std::fabs(value) <= 14 * 3600) {
        weather.utc_offset_s = static_cast<int32_t>(value);
    }
    const cJSON *dates = cJSON_GetObjectItemCaseSensitive(daily, "time");
    for (int i = 0; i < kDays && cJSON_IsArray(dates); ++i) {
        const cJSON *date = cJSON_GetArrayItem(dates, i);
        Day day;
        double max = 0;
        double min = 0;
        if (!cJSON_IsString(date) ||
            std::sscanf(date->valuestring, "%4d-%2d-%2d", &day.year, &day.month, &day.day) != 3 ||
            day.month < 1 || day.month > 12 || day.day < 1 || day.day > 31 ||
            !number_at(daily, "temperature_2m_max", i, max) || !number_at(daily, "temperature_2m_min", i, min) ||
            !plausible_temperature(max) || !plausible_temperature(min)) {
            break;
        }
        day.max = static_cast<float>(max);
        day.min = static_cast<float>(min);
        if (number_at(daily, "weather_code", i, value)) {
            day.code = code_or_unknown(value);
        }
        if (number_at(daily, "precipitation_probability_max", i, value) && value >= 0 && value <= 100) {
            day.rain_chance = static_cast<int>(std::lround(value));
        }
        weather.days[weather.day_count++] = day;
    }
    weather.units = units;
    weather.as_of = now;
    weather.valid = true;
    out = weather;
    return true;
}

bool parse_place(const std::string &json, Place &out)
{
    Json root(cJSON_ParseWithLength(json.data(), json.size()));
    const cJSON *results = cJSON_GetObjectItemCaseSensitive(root.node, "results");
    const cJSON *first = cJSON_IsArray(results) ? cJSON_GetArrayItem(results, 0) : nullptr;
    double latitude = 0;
    double longitude = 0;
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(first, "name");
    if (!cJSON_IsObject(first) || !cJSON_IsString(name) || name->valuestring[0] == '\0' ||
        !number(first, "latitude", latitude) || !number(first, "longitude", longitude) || std::fabs(latitude) > 90 ||
        std::fabs(longitude) > 180) {
        return false;
    }
    Place place;
    place.label = name->valuestring;
    for (const char *field : {"admin1", "country"}) {
        const cJSON *part = cJSON_GetObjectItemCaseSensitive(first, field);
        if (cJSON_IsString(part) && part->valuestring[0] != '\0' && place.label != part->valuestring) {
            place.label += ", ";
            place.label += part->valuestring;
        }
    }
    if (place.label.size() > 80) {
        place.label.resize(80);  // the caller cleans it to valid UTF-8
    }
    place.latitude = latitude;
    place.longitude = longitude;
    out = place;
    return true;
}

std::string to_json(const Weather &weather)
{
    Json root(cJSON_CreateObject());
    cJSON_AddNumberToObject(root.node, "v", 1);
    cJSON_AddNumberToObject(root.node, "as_of", static_cast<double>(weather.as_of));
    cJSON_AddNumberToObject(root.node, "utc_offset_seconds", weather.utc_offset_s);
    cJSON_AddBoolToObject(root.node, "fahrenheit", weather.units == Units::Fahrenheit);
    cJSON *current = cJSON_AddObjectToObject(root.node, "current");
    cJSON_AddNumberToObject(current, "temperature_2m", weather.temperature);
    cJSON_AddNumberToObject(current, "relative_humidity_2m", weather.humidity);
    cJSON_AddNumberToObject(current, "weather_code", weather.code);
    cJSON_AddNumberToObject(current, "wind_speed_10m", weather.wind);
    cJSON *daily = cJSON_AddObjectToObject(root.node, "daily");
    cJSON *time = cJSON_AddArrayToObject(daily, "time");
    cJSON *codes = cJSON_AddArrayToObject(daily, "weather_code");
    cJSON *maxes = cJSON_AddArrayToObject(daily, "temperature_2m_max");
    cJSON *mins = cJSON_AddArrayToObject(daily, "temperature_2m_min");
    cJSON *rain = cJSON_AddArrayToObject(daily, "precipitation_probability_max");
    for (int i = 0; i < weather.day_count; ++i) {
        const Day &day = weather.days[i];
        char date[16];
        std::snprintf(date, sizeof(date), "%04d-%02d-%02d", day.year, day.month, day.day);
        cJSON_AddItemToArray(time, cJSON_CreateString(date));
        cJSON_AddItemToArray(codes, cJSON_CreateNumber(day.code));
        cJSON_AddItemToArray(maxes, cJSON_CreateNumber(day.max));
        cJSON_AddItemToArray(mins, cJSON_CreateNumber(day.min));
        cJSON_AddItemToArray(rain, cJSON_CreateNumber(day.rain_chance));
    }
    char *text = cJSON_PrintUnformatted(root.node);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    return out;
}

bool from_json(const std::string &json, Weather &out)
{
    Json root(cJSON_ParseWithLength(json.data(), json.size()));
    double version = 0;
    double as_of = 0;
    if (!cJSON_IsObject(root.node) || !number(root.node, "v", version) || version != 1 ||
        !number(root.node, "as_of", as_of) || as_of <= 0) {
        return false;
    }
    const bool fahrenheit = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root.node, "fahrenheit"));
    // The cache keeps the forecast's own shape, so the same parser reads it.
    Weather weather;
    if (!parse_forecast(json, fahrenheit ? Units::Fahrenheit : Units::Celsius, static_cast<int64_t>(as_of),
                        weather)) {
        return false;
    }
    out = weather;
    return true;
}

const char *describe(int code)
{
    switch (code) {
    case 0:
        return "Clear";
    case 1:
        return "Mainly clear";
    case 2:
        return "Partly cloudy";
    case 3:
        return "Overcast";
    case 45:
    case 48:
        return "Fog";
    case 51:
    case 53:
    case 55:
        return "Drizzle";
    case 56:
    case 57:
        return "Freezing drizzle";
    case 61:
        return "Light rain";
    case 63:
        return "Rain";
    case 65:
        return "Heavy rain";
    case 66:
    case 67:
        return "Freezing rain";
    case 71:
        return "Light snow";
    case 73:
        return "Snow";
    case 75:
        return "Heavy snow";
    case 77:
        return "Snow grains";
    case 80:
    case 81:
        return "Showers";
    case 82:
        return "Heavy showers";
    case 85:
    case 86:
        return "Snow showers";
    case 95:
        return "Thunderstorm";
    case 96:
    case 99:
        return "Thunderstorm, hail";
    default:
        return "";
    }
}

const char *comfort(const Indoor &indoor)
{
    if (!indoor.valid) {
        return "";
    }
    if (indoor.celsius < 17) {
        return "Chilly";
    }
    if (indoor.celsius > 27) {
        return "Warm";
    }
    if (indoor.humidity < 30) {
        return "A bit dry";
    }
    if (indoor.humidity > 65) {
        return "Quite humid";
    }
    return "Comfortable";
}

float to_units(float celsius, Units units)
{
    return units == Units::Fahrenheit ? celsius * 9.0f / 5.0f + 32.0f : celsius;
}

}  // namespace pip::env
