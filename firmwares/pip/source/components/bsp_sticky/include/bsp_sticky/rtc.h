#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"

namespace bsp {

// Calendar time as the PCF8563 stores it. On our unit the RTC holds UTC.
struct RtcTime {
    int year = 2000;  // 2000-2099
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
};

esp_err_t rtc_init(i2c_master_bus_handle_t bus);

// Returns ESP_ERR_INVALID_STATE when the chip says its time can't be trusted
// (low-voltage flag set) or the registers hold malformed data.
esp_err_t rtc_read(RtcTime &time);

// Sets the time and clears the low-voltage flag.
esp_err_t rtc_write(const RtcTime &time);

}  // namespace bsp
