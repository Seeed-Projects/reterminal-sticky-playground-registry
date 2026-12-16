#include "bsp_sticky/fuel_gauge.h"

#include "bsp_sticky/pins.h"
#include "esp_check.h"

// BQ27220 standard commands (TI BQ27220 technical reference manual). Each
// returns a little-endian 16-bit value.
namespace bsp {
namespace {

constexpr char kTag[] = "bsp_fuel_gauge";
constexpr int kTimeoutMs = 50;

constexpr uint8_t kCmdTemperature = 0x06;     // 0.1 K
constexpr uint8_t kCmdVoltage = 0x08;         // mV
constexpr uint8_t kCmdRemaining = 0x10;       // mAh (0.1 mAh on this unit)
constexpr uint8_t kCmdAverageCurrent = 0x14;  // mA, signed
constexpr uint8_t kCmdStateOfCharge = 0x2C;   // %

i2c_master_dev_handle_t s_device = nullptr;

esp_err_t read_word(uint8_t command, uint16_t &value)
{
    uint8_t raw[2] = {};
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(s_device, &command, 1, raw, sizeof(raw), kTimeoutMs), kTag,
                        "command 0x%02x", command);
    value = static_cast<uint16_t>(raw[0] | (raw[1] << 8));
    return ESP_OK;
}

}  // namespace

esp_err_t fuel_gauge_init(i2c_master_bus_handle_t bus)
{
    if (s_device != nullptr) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(bus != nullptr, ESP_ERR_INVALID_ARG, kTag, "no I2C bus");
    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = i2c_addr::kFuelGauge;
    config.scl_speed_hz = 100000;
    return i2c_master_bus_add_device(bus, &config, &s_device);
}

esp_err_t fuel_gauge_read(FuelGaugeReading &reading)
{
    ESP_RETURN_ON_FALSE(s_device != nullptr, ESP_ERR_INVALID_STATE, kTag, "not initialized");
    uint16_t soc = 0;
    uint16_t millivolts = 0;
    uint16_t current = 0;
    uint16_t deci_kelvin = 0;
    uint16_t remaining = 0;
    ESP_RETURN_ON_ERROR(read_word(kCmdStateOfCharge, soc), kTag, "state of charge");
    ESP_RETURN_ON_ERROR(read_word(kCmdVoltage, millivolts), kTag, "voltage");
    ESP_RETURN_ON_ERROR(read_word(kCmdAverageCurrent, current), kTag, "average current");
    ESP_RETURN_ON_ERROR(read_word(kCmdTemperature, deci_kelvin), kTag, "temperature");
    ESP_RETURN_ON_ERROR(read_word(kCmdRemaining, remaining), kTag, "remaining capacity");

    reading.percent = soc > 100 ? 100 : soc;
    reading.millivolts = millivolts;
    reading.average_milliamps = static_cast<int16_t>(current);
    reading.remaining = remaining;
    reading.temperature_c = deci_kelvin / 10.0F - 273.15F;
    return ESP_OK;
}

}  // namespace bsp
