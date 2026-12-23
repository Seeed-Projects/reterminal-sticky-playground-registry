#include "bsp_sticky/sht40.h"

#include "bsp_sticky/pins.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Sensirion SHT40 (SHT4x datasheet): one command starts a
// measurement, and the result is two 16-bit words, each followed by a CRC-8.
namespace bsp {
namespace {

constexpr char kTag[] = "bsp_sht40";
constexpr int kTimeoutMs = 50;
constexpr uint8_t kMeasureHighPrecision = 0xFD;
constexpr int kMeasureMs = 10;  // 8.3 ms at most

i2c_master_dev_handle_t s_device = nullptr;

// CRC-8, polynomial 0x31, initial value 0xFF.
uint8_t crc8(const uint8_t *data, int length)
{
    uint8_t crc = 0xFF;
    for (int i = 0; i < length; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 0x80) != 0 ? static_cast<uint8_t>(crc << 1 ^ 0x31) : static_cast<uint8_t>(crc << 1);
        }
    }
    return crc;
}

}  // namespace

esp_err_t sht40_init(i2c_master_bus_handle_t bus)
{
    if (s_device != nullptr) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(bus != nullptr, ESP_ERR_INVALID_ARG, kTag, "no I2C bus");
    i2c_device_config_t config = {};
    config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    config.device_address = i2c_addr::kSht40;
    config.scl_speed_hz = 100000;
    return i2c_master_bus_add_device(bus, &config, &s_device);
}

esp_err_t sht40_read(Sht40Reading &reading)
{
    ESP_RETURN_ON_FALSE(s_device != nullptr, ESP_ERR_INVALID_STATE, kTag, "not initialized");
    ESP_RETURN_ON_ERROR(i2c_master_transmit(s_device, &kMeasureHighPrecision, 1, kTimeoutMs), kTag, "measure");
    vTaskDelay(pdMS_TO_TICKS(kMeasureMs));
    uint8_t raw[6] = {};
    ESP_RETURN_ON_ERROR(i2c_master_receive(s_device, raw, sizeof(raw), kTimeoutMs), kTag, "read");
    if (crc8(raw, 2) != raw[2] || crc8(raw + 3, 2) != raw[5]) {
        return ESP_ERR_INVALID_CRC;
    }
    const float t_ticks = static_cast<float>(raw[0] << 8 | raw[1]);
    const float rh_ticks = static_cast<float>(raw[3] << 8 | raw[4]);
    reading.celsius = -45.0f + 175.0f * t_ticks / 65535.0f;
    const float humidity = -6.0f + 125.0f * rh_ticks / 65535.0f;
    reading.humidity = humidity < 0 ? 0 : humidity > 100 ? 100 : humidity;
    return ESP_OK;
}

}  // namespace bsp
