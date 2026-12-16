#include "bsp_sticky/power.h"

#include <cstdio>
#include <initializer_list>

#include "bsp_sticky/buttons.h"
#include "bsp_sticky/pins.h"
#include "esp_log.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace bsp {
namespace {

constexpr char kTag[] = "bsp_power";
// The buttons have external 10 kOhm pull-ups (FreeInk's Sticky profile), so
// all three can wake the chip on a low level.
constexpr gpio_num_t kWakeButtons[] = {pin::kButtonOk, pin::kButtonUp, pin::kButtonDown};

// Drives an output and keeps it there through deep sleep. The level is set
// before the hold is released: after a wake that skipped board_init() (a
// sensor-only timer wake) the pins are still held, and releasing first would
// let the power latch drop for a moment.
void hold_output(gpio_num_t pin, int level)
{
    gpio_set_direction(pin, GPIO_MODE_OUTPUT);
    gpio_set_level(pin, level);
    gpio_hold_dis(pin);
    gpio_hold_en(pin);
}

void wait_for_release()
{
    for (int i = 0; i < 250 && buttons_read() != 0; ++i) {  // up to 5 s
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    vTaskDelay(pdMS_TO_TICKS(60));  // debounce, so a release bounce doesn't wake us at once
}

}  // namespace

bool external_power()
{
    static bool configured = false;
    if (!configured) {
        gpio_config_t config = {};
        config.pin_bit_mask = 1ULL << pin::kExternalPower;
        config.mode = GPIO_MODE_INPUT;
        configured = gpio_config(&config) == ESP_OK;
    }
    return gpio_get_level(pin::kExternalPower) != 0;
}

const char *wake_reason_name(WakeReason reason)
{
    switch (reason) {
    case WakeReason::PowerOn:
        return "power-on";
    case WakeReason::Button:
        return "button";
    case WakeReason::Timer:
        return "timer";
    case WakeReason::Other:
        return "other";
    }
    return "?";
}

WakeReason wake_reason(uint8_t &buttons)
{
    buttons = 0;
    switch (esp_sleep_get_wakeup_cause()) {
    case ESP_SLEEP_WAKEUP_EXT1: {
        const uint64_t status = esp_sleep_get_ext1_wakeup_status();
        if (status & (1ULL << pin::kButtonUp)) {
            buttons |= kButtonUp;
        }
        if (status & (1ULL << pin::kButtonDown)) {
            buttons |= kButtonDown;
        }
        if (status & (1ULL << pin::kButtonOk)) {
            buttons |= kButtonOk;
        }
        return WakeReason::Button;
    }
    case ESP_SLEEP_WAKEUP_TIMER:
        return WakeReason::Timer;
    case ESP_SLEEP_WAKEUP_UNDEFINED:
        return WakeReason::PowerOn;
    default:
        return WakeReason::Other;
    }
}

void deep_sleep(uint32_t timer_wakeup_s)
{
    wait_for_release();

    // Keep the board powered, everything else off.
    hold_output(pin::kPowerHold, 1);
    hold_output(pin::kPowerLock, 1);
    hold_output(pin::kChargeEnableN, 0);  // so USB still charges while asleep
    for (gpio_num_t gpio : {pin::kEpdEnable, pin::kTouchEnable, pin::kTouchReset, pin::kMicEnable, pin::kSdEnable,
                            pin::kBuzzer}) {
        hold_output(gpio, 0);
    }

    uint64_t mask = 0;
    for (gpio_num_t gpio : kWakeButtons) {
        gpio_hold_dis(gpio);
        gpio_set_direction(gpio, GPIO_MODE_INPUT);
        gpio_pullup_en(gpio);
        gpio_pulldown_dis(gpio);
        gpio_hold_en(gpio);
        mask |= 1ULL << gpio;
    }
    esp_sleep_enable_ext1_wakeup_io(mask, ESP_EXT1_WAKEUP_ANY_LOW);
    if (timer_wakeup_s > 0) {
        esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(timer_wakeup_s) * 1000000ULL);
    }
    gpio_deep_sleep_hold_en();

    if (timer_wakeup_s > 0) {
        ESP_LOGI(kTag, "deep sleep: wake on any button or in %lu s", static_cast<unsigned long>(timer_wakeup_s));
    } else {
        ESP_LOGI(kTag, "deep sleep: wake on any button");
    }
    std::fflush(stdout);
    vTaskDelay(pdMS_TO_TICKS(50));
    esp_deep_sleep_start();
}

}  // namespace bsp
