#include "bsp_sticky/rtc.h"

#include <initializer_list>

#include "bsp_sticky/pins.h"
#include "esp_check.h"

// PCF8563 real-time clock (NXP datasheet): seven BCD time registers from 0x02.
namespace bsp {
namespace {

constexpr char kTag[] = "bsp_rtc";
constexpr int kTimeoutMs = 50;
constexpr uint8_t kRegSeconds = 0x02;
constexpr uint8_t kLowVoltage = 0x80;  // in the seconds register

i2c_master_dev_handle_t s_device = nullptr;

bool is_bcd(uint8_t value)
{
    return (value & 0x0F) <= 9 && (value >> 4) <= 9;
}

int from_bcd(uint8_t value)
{
    return (value >> 4) * 10 + (value & 0x0F);
}

uint8_t to_bcd(int value)
{
    return static_cast<uint8_t>(((value / 10) << 4) | (value % 10));
}

}  // namespace

esp_err_t rtc_init(i2c_master_bus_handle_t bus)
{
    if (s_device != nullptr) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(bus != nullptr, ESP_ERR_INVALID_ARG, kTag, "no I2C bus");
    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = i2c_addr::kRtc;
    config.scl_speed_hz = 100000;
    return i2c_master_bus_add_device(bus, &config, &s_device);
}

esp_err_t rtc_read(RtcTime &time)
{
    ESP_RETURN_ON_FALSE(s_device != nullptr, ESP_ERR_INVALID_STATE, kTag, "not initialized");
    const uint8_t reg = kRegSeconds;
    uint8_t raw[7] = {};
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(s_device, &reg, 1, raw, sizeof(raw), kTimeoutMs), kTag,
                        "read time");
    if ((raw[0] & kLowVoltage) != 0) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t second = raw[0] & 0x7F;
    const uint8_t minute = raw[1] & 0x7F;
    const uint8_t hour = raw[2] & 0x3F;
    const uint8_t day = raw[3] & 0x3F;
    const uint8_t month = raw[5] & 0x1F;  // bit 7 is the century flag
    const uint8_t year = raw[6];
    for (uint8_t value : {second, minute, hour, day, month, year}) {
        if (!is_bcd(value)) {
            return ESP_ERR_INVALID_STATE;
        }
    }
    time.second = from_bcd(second);
    time.minute = from_bcd(minute);
    time.hour = from_bcd(hour);
    time.day = from_bcd(day);
    time.month = from_bcd(month);
    time.year = 2000 + from_bcd(year);
    const bool in_range = time.second < 60 && time.minute < 60 && time.hour < 24 && time.day >= 1 &&
                          time.day <= 31 && time.month >= 1 && time.month <= 12;
    return in_range ? ESP_OK : ESP_ERR_INVALID_STATE;
}

esp_err_t rtc_write(const RtcTime &time)
{
    ESP_RETURN_ON_FALSE(s_device != nullptr, ESP_ERR_INVALID_STATE, kTag, "not initialized");
    const uint8_t frame[8] = {
        kRegSeconds,       to_bcd(time.second), to_bcd(time.minute), to_bcd(time.hour), to_bcd(time.day),
        0 /* weekday */,   to_bcd(time.month),  to_bcd(time.year % 100),
    };
    return i2c_master_transmit(s_device, frame, sizeof(frame), kTimeoutMs);
}

}  // namespace bsp
