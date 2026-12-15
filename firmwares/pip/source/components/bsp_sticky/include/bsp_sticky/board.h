#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"

namespace bsp {

// Latches board power, releases pins held through deep sleep, deselects the SD
// card on the shared SPI bus, and creates the sensor I2C bus. Call this first.
esp_err_t board_init();

// Creates only the sensor I2C bus, leaving every pin held from deep sleep as it
// is: for a short timer wake that reads a sensor and sleeps again without
// powering anything else. board_init() calls it too.
esp_err_t sensor_bus_init();

// I2C1 bus shared by the fuel gauge, RTC, SHT40 and IMU. Valid after
// board_init() or sensor_bus_init().
i2c_master_bus_handle_t sensor_bus();

bool woke_from_deep_sleep();

}  // namespace bsp
