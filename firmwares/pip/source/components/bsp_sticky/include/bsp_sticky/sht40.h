#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"

namespace bsp {

struct Sht40Reading {
    float celsius = 0;
    float humidity = 0;  // percent relative humidity, 0-100
};

esp_err_t sht40_init(i2c_master_bus_handle_t bus);
// One high-precision measurement (about 10 ms). ESP_ERR_INVALID_CRC when the
// sensor's checksum doesn't match.
esp_err_t sht40_read(Sht40Reading &reading);

}  // namespace bsp
