// The Environment tool's device side: the indoor sensor, its history and the weather.
#include "app.h"

namespace app {

// The newest valid cached forecast, if any.
pip::env::Weather load_weather()
{
    pip::env::Weather best;
    for (const std::string &copy : pip::storage::read_copies(kWeatherRecord)) {
        pip::env::Weather candidate;
        if (pip::env::from_json(copy, candidate) && (!best.valid || candidate.as_of > best.as_of)) {
            best = candidate;
        }
    }
    if (best.valid) {
        ESP_LOGI(kTag, "loaded the cached weather (%" PRId64 " s old)", s_wall_valid ? wall_now() - best.as_of : 0);
    }
    return best;
}

// A forecast the network service fetched: parse it, show it, keep it.
void take_fetched_weather(pip::ui::Shell &shell, bool storage_ok)
{
    std::string json;
    bool fahrenheit = false;
    if (!pip::net::take_weather(json, fahrenheit)) {
        return;
    }
    pip::env::Weather weather;
    if (!pip::env::parse_forecast(json, fahrenheit ? pip::env::Units::Fahrenheit : pip::env::Units::Celsius,
                                  wall_now(), weather)) {
        ESP_LOGW(kTag, "weather: the reply didn't parse (%u bytes)", static_cast<unsigned>(json.size()));
        return;
    }
    shell.set_weather(weather);
    if (storage_ok && weather.as_of > 0) {
        const esp_err_t result = pip::storage::write_atomic(kWeatherRecord, pip::env::to_json(weather));
        ESP_LOGI(kTag, "weather: %d days, saved: %s", weather.day_count, esp_err_to_name(result));
    }
}

bool save_history()
{
    const esp_err_t result = pip::storage::write_atomic(kHistoryRecord, pip::env::to_json(s_sleep.history));
    ESP_LOGI(kTag, "saved the indoor history: %s", esp_err_to_name(result));
    if (result == ESP_OK) {
        s_history_unsaved = false;
    }
    return result == ESP_OK;
}

// The copy with the newest half hour, if any.
void load_history()
{
    pip::env::clear(s_sleep.history);
    for (const std::string &copy : pip::storage::read_copies(kHistoryRecord)) {
        pip::env::History candidate;
        if (pip::env::from_json(copy, candidate) && candidate.newest > s_sleep.history.newest) {
            s_sleep.history = candidate;
        }
    }
    if (s_sleep.history.newest > 0) {
        ESP_LOGI(kTag, "loaded the indoor history from %s", kHistoryRecord);
    }
}

pip::env::Indoor read_indoor()
{
    pip::env::Indoor indoor;
    bsp::Sht40Reading reading;
    const esp_err_t result = bsp::sht40_read(reading);
    if (result == ESP_OK) {
        indoor.valid = true;
        indoor.celsius = reading.celsius;
        indoor.humidity = reading.humidity;
    } else {
        ESP_LOGW(kTag, "SHT40 read failed: %s", esp_err_to_name(result));
    }
    return indoor;
}

// A reading for Environment, which also goes into the history when its half
// hour has none yet.
void take_indoor(pip::ui::Shell &shell)
{
    const pip::env::Indoor indoor = read_indoor();
    shell.set_indoor(indoor);
    if (s_wall_valid && pip::env::record(s_sleep.history, wall_now(), indoor)) {
        s_history_unsaved = true;
        shell.history_updated();
    }
}

}  // namespace app
