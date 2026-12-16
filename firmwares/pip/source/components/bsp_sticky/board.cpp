#include "bsp_sticky/board.h"

#include "bsp_sticky/pins.h"
#include "esp_check.h"
#include "esp_sleep.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace bsp {
namespace {

constexpr char kTag[] = "bsp_board";

// Outputs that the sleep code holds through deep sleep. A held pin ignores
// writes, so every hold must be released before the pin is used again.
constexpr gpio_num_t kSleepHeldPins[] = {
    pin::kPowerHold,  pin::kPowerLock, pin::kButtonOk, pin::kEpdEnable, pin::kTouchEnable,
    pin::kTouchReset, pin::kMicEnable, pin::kSdEnable, pin::kBuzzer,    pin::kChargeEnableN,
};

i2c_master_bus_handle_t s_sensor_bus = nullptr;

esp_err_t configure_output(gpio_num_t pin, int level)
{
    gpio_config_t config = {};
    config.pin_bit_mask = 1ULL << pin;
    config.mode = GPIO_MODE_OUTPUT;
    ESP_RETURN_ON_ERROR(gpio_config(&config), kTag, "configure GPIO%d", pin);
    return gpio_set_level(pin, level);
}

}  // namespace

bool woke_from_deep_sleep()
{
    return esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_UNDEFINED;
}

esp_err_t board_init()
{
    if (woke_from_deep_sleep()) {
        // The latch pins were held high through sleep. Drive them high before
        // releasing the holds so the board never drops its own power.
        gpio_set_direction(pin::kPowerHold, GPIO_MODE_OUTPUT);
        gpio_set_level(pin::kPowerHold, 1);
        gpio_set_direction(pin::kPowerLock, GPIO_MODE_OUTPUT);
        gpio_set_level(pin::kPowerLock, 1);
    }

    gpio_deep_sleep_hold_dis();
    for (gpio_num_t pin : kSleepHeldPins) {
        gpio_hold_dis(pin);
    }

    ESP_RETURN_ON_ERROR(configure_output(pin::kPowerHold, 1), kTag, "latch power hold");
    ESP_RETURN_ON_ERROR(configure_output(pin::kPowerLock, 1), kTag, "latch power lock");
    // EN_BAT_CHGn is active low. Left floating, the battery sometimes doesn't
    // charge on USB (seen 2026-11-05 at 65%); the demo drives it low too.
    ESP_RETURN_ON_ERROR(configure_output(pin::kChargeEnableN, 0), kTag, "enable charger");
    // Let the rails settle before touching buses. The demo waits 100 ms; worth
    // shortening once wake-to-first-frame is being optimized.
    vTaskDelay(pdMS_TO_TICKS(100));

    const esp_err_t isr_result = gpio_install_isr_service(0);
    if (isr_result != ESP_OK && isr_result != ESP_ERR_INVALID_STATE) {
        return isr_result;
    }

    // The SD card shares SPI2 with the panel: keep it deselected until the
    // storage service takes the bus.
    ESP_RETURN_ON_ERROR(configure_output(pin::kSdCs, 1), kTag, "deselect SD");
    ESP_RETURN_ON_ERROR(configure_output(pin::kSdEnable, 1), kTag, "SD enable line");

    return sensor_bus_init();
}

esp_err_t sensor_bus_init()
{
    if (s_sensor_bus == nullptr) {
        i2c_master_bus_config_t bus_config = {};
        bus_config.i2c_port = I2C_NUM_1;
        bus_config.sda_io_num = pin::kSensorSda;
        bus_config.scl_io_num = pin::kSensorScl;
        bus_config.clk_source = I2C_CLK_SRC_DEFAULT;
        bus_config.glitch_ignore_cnt = 7;
        bus_config.flags.enable_internal_pullup = 1;
        ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus_config, &s_sensor_bus), kTag, "sensor I2C bus");
    }
    return ESP_OK;
}

i2c_master_bus_handle_t sensor_bus()
{
    return s_sensor_bus;
}

}  // namespace bsp
