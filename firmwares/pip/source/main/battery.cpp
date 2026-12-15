// The battery (plan §3.6): reading it, and what a low or flat one stops.
#include "app.h"

#include "esp_app_desc.h"

namespace app {
#ifdef PIP_BATTERY_TEST
// Battery test build: each reading pretends 3 points less, on battery, from
// 20% at power-on: low at the third reading (~2 min), nearly empty at the
// sixth (~5 min). RTC memory keeps it through deep sleep, so a wake after the
// critical sleep is still critical. Flash the normal build back after.
RTC_DATA_ATTR int s_test_percent = 20;
#endif

// The gauge's state of charge and voltage, and whether USB power is in.
pip::state::BatteryReading read_battery()
{
    pip::state::BatteryReading out;
    out.external = bsp::external_power();
    bsp::FuelGaugeReading reading;
    if (bsp::fuel_gauge_read(reading) == ESP_OK) {
        out.percent = reading.percent;
        out.millivolts = reading.millivolts;
        ESP_LOGI(kTag, "battery %d%%, %d mV, average %d mA%s", reading.percent, reading.millivolts,
                 reading.average_milliamps, out.external ? ", on USB" : "");
    }
#ifdef PIP_BATTERY_TEST
    ESP_LOGW(kTag, "BATTERY TEST BUILD: pretending %d%%, on battery", s_test_percent);
    out.percent = s_test_percent;
    out.external = false;
    s_test_percent = std::max(0, s_test_percent - 3);
#endif
    return out;
}

int read_battery_percent()
{
    return read_battery().percent;
}

// The battery just turned low (plan §3.6): the long radio jobs stop. A sync,
// scan, check or voice-note send ends by itself within seconds, so it's left
// to finish; nothing new starts while the battery stays low.
void stop_radio_for_battery()
{
    switch (pip::net::status().activity) {
    case pip::net::Activity::Listening:
        pip::net::request_listen_stop();  // a capture closes its file first
        break;
    case pip::net::Activity::Portal:
        pip::net::request_portal_stop();
        break;
    case pip::net::Activity::Setup:
        pip::net::request_setup_stop();
        break;
    default:
        break;
    }
    if (s_social_started) {
        pip::social::ble::set_discoverable(false, 0, 0);
        pip::social::ble::stop_scan();
    }
    ESP_LOGI(kTag, "battery low: radio work stopped");
}

// What Settings' About page shows from here: the build, the battery and the
// card. The shell redraws only when something changed.
void update_about(pip::ui::Shell &shell)
{
    pip::ui::AboutInfo about;
    about.firmware = esp_app_get_description()->version;
    about.millivolts = s_battery.millivolts;
    about.usb = s_battery.external;
    about.card = s_card;
    shell.set_about(about);
}

// A fresh battery reading: the status strip, the level, and what it stops.
void apply_battery(pip::ui::Shell &shell, const pip::state::BatteryReading &reading)
{
    s_battery.external = reading.external;
    if (reading.percent >= 0) {
        s_battery.percent = reading.percent;
        s_battery.millivolts = reading.millivolts;
        s_battery_percent = reading.percent;
        shell.set_battery(reading.percent);
    }
    const pip::state::BatteryLevel before = s_power;
    s_power = pip::state::next_battery_level(before, reading);
    shell.set_power(s_power, now_ms());
    if (s_power != before) {
        ESP_LOGI(kTag, "battery level: %s -> %s", pip::state::battery_level_name(before),
                 pip::state::battery_level_name(s_power));
    }
    if (pip::state::radio_allowed(before) && !pip::state::radio_allowed(s_power)) {
        stop_radio_for_battery();
    }
}

}  // namespace app
