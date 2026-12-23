#include "bsp_sticky/touch.h"

#include <initializer_list>

#include "bsp_sticky/pins.h"
#include "driver/i2c_master.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// GT911 on its own I2C0 bus. Register map and reset/address-select sequence
// from the Goodix GT911 datasheet; delays follow what the Seeed demo and
// Sticky Bunny use on this board.
namespace bsp {
namespace {

constexpr char kTag[] = "bsp_touch";
constexpr int kTimeoutMs = 50;

constexpr uint16_t kRegProductId = 0x8140;  // "911\0"
constexpr uint16_t kRegResolution = 0x8146; // x max, y max (little endian)
constexpr uint16_t kRegStatus = 0x814E;     // bit 7: report ready, bits 0-3: touch count
constexpr uint16_t kRegPoints = 0x814F;     // point records: track ID, x, y, size, reserved
constexpr size_t kPointBytes = 8;

// The demo runs this bus at 100 kHz with only the internal pull-ups; match it.
constexpr uint32_t kBusSpeedHz = 100000;

i2c_master_bus_handle_t s_bus = nullptr;
i2c_master_dev_handle_t s_device = nullptr;
uint16_t s_max_x = 2048;
uint16_t s_max_y = 2048;
TouchStats s_stats;
int s_status_logs_left = 12;
volatile uint32_t s_int_edges = 0;

void IRAM_ATTR on_int_edge(void *)
{
    s_int_edges = s_int_edges + 1;
}

esp_err_t read_registers(uint16_t reg, uint8_t *data, size_t length)
{
    const uint8_t address[2] = {static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg)};
    return i2c_master_transmit_receive(s_device, address, sizeof(address), data, length, kTimeoutMs);
}

void log_hex(const char *label, uint16_t reg, size_t length)
{
    uint8_t data[16] = {};
    if (length > sizeof(data) || read_registers(reg, data, length) != ESP_OK) {
        ESP_LOGW(kTag, "%s: read 0x%04x failed", label, reg);
        return;
    }
    char text[16 * 3 + 1] = {};
    for (size_t i = 0; i < length; ++i) {
        snprintf(text + i * 3, 4, "%02x ", data[i]);
    }
    ESP_LOGI(kTag, "%s @0x%04x: %s", label, reg, text);
}

esp_err_t write_register(uint16_t reg, uint8_t value)
{
    const uint8_t frame[3] = {static_cast<uint8_t>(reg >> 8), static_cast<uint8_t>(reg), value};
    return i2c_master_transmit(s_device, frame, sizeof(frame), kTimeoutMs);
}

esp_err_t configure_output(gpio_num_t pin, int level)
{
    gpio_config_t config = {};
    config.pin_bit_mask = 1ULL << pin;
    config.mode = GPIO_MODE_OUTPUT;
    ESP_RETURN_ON_ERROR(gpio_config(&config), kTag, "configure GPIO%d", pin);
    return gpio_set_level(pin, level);
}

// Resets the GT911 and selects its I2C address: INT low on the rising edge of
// reset selects 0x5D, INT high selects 0x14. Afterwards INT is driven low for
// 50 ms before it is released ("INT sync", as in the Goodix reference sequence
// and the Linux goodix driver). Without that step this unit's controller still
// answers ID reads but never loads its config or reports touches; the demo's
// INT-high-then-release sequence misses it.
esp_err_t reset_and_select(uint8_t address)
{
    const int select_level = address == 0x14 ? 1 : 0;
    ESP_RETURN_ON_ERROR(configure_output(pin::kTouchReset, 0), kTag, "reset low");
    ESP_RETURN_ON_ERROR(configure_output(pin::kTouchInt, select_level), kTag, "int select level");
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(pin::kTouchReset, 1);
    vTaskDelay(pdMS_TO_TICKS(10));  // address latched; hold the select level a while longer
    gpio_set_level(pin::kTouchInt, 0);
    vTaskDelay(pdMS_TO_TICKS(50));  // INT sync
    gpio_config_t input = {};
    input.pin_bit_mask = 1ULL << pin::kTouchInt;
    input.mode = GPIO_MODE_INPUT;
    ESP_RETURN_ON_ERROR(gpio_config(&input), kTag, "int input");
    vTaskDelay(pdMS_TO_TICKS(50));
    return ESP_OK;
}

bool attach(uint8_t address)
{
    if (s_device != nullptr) {
        i2c_master_bus_rm_device(s_device);
        s_device = nullptr;
    }
    if (i2c_master_probe(s_bus, address, kTimeoutMs) != ESP_OK) {
        return false;
    }
    i2c_device_config_t device = {};
    device.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    device.device_address = address;
    device.scl_speed_hz = kBusSpeedHz;
    return i2c_master_bus_add_device(s_bus, &device, &s_device) == ESP_OK;
}

}  // namespace

esp_err_t touch_init()
{
    if (s_device != nullptr) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(configure_output(pin::kTouchEnable, 1), kTag, "touch power");
    vTaskDelay(pdMS_TO_TICKS(250));  // the demo waits this long after power-up

    i2c_master_bus_config_t bus = {};
    bus.i2c_port = I2C_NUM_0;
    bus.sda_io_num = pin::kTouchSda;
    bus.scl_io_num = pin::kTouchScl;
    bus.clk_source = I2C_CLK_SRC_DEFAULT;
    bus.glitch_ignore_cnt = 7;
    bus.flags.enable_internal_pullup = 1;
    ESP_RETURN_ON_ERROR(i2c_new_master_bus(&bus, &s_bus), kTag, "touch I2C bus");

    // 0x5D first: that is the sequence CrossMux/FreeInk use, with touch verified
    // working on this unit. 0x14 (Seeed demo, Sticky Bunny) is the fallback.
    uint8_t address = 0;
    for (uint8_t candidate : {i2c_addr::kTouch, i2c_addr::kTouchAlt}) {
        ESP_RETURN_ON_ERROR(reset_and_select(candidate), kTag, "reset");
        if (attach(candidate)) {
            address = candidate;
            break;
        }
    }
    ESP_RETURN_ON_FALSE(address != 0, ESP_ERR_NOT_FOUND, kTag, "GT911 not found at 0x5D or 0x14");

    uint8_t id[4] = {};
    ESP_RETURN_ON_ERROR(read_registers(kRegProductId, id, sizeof(id)), kTag, "read product ID");
    uint8_t range[4] = {};
    if (read_registers(kRegResolution, range, sizeof(range)) == ESP_OK) {
        const uint16_t x = static_cast<uint16_t>(range[0] | (range[1] << 8));
        const uint16_t y = static_cast<uint16_t>(range[2] | (range[3] << 8));
        if (x != 0 && y != 0) {
            s_max_x = x;
            s_max_y = y;
        }
    }
    write_register(kRegStatus, 0);
    ESP_LOGI(kTag, "GT911 product '%c%c%c' at 0x%02x, range %ux%u", id[0], id[1], id[2], address, s_max_x, s_max_y);

    // Bring-up diagnostics: product info block and the start of the config block
    // (version, output range, touch count, module switches).
    log_hex("product info", kRegProductId, 14);
    log_hex("config head", 0x8047, 8);
    log_hex("config tail", 0x80F8, 8);  // ends with checksum (0x80FF) and refresh flag (0x8100)

    gpio_set_intr_type(pin::kTouchInt, GPIO_INTR_ANYEDGE);
    if (gpio_isr_handler_add(pin::kTouchInt, on_int_edge, nullptr) == ESP_OK) {
        gpio_intr_enable(pin::kTouchInt);
    }
    ESP_LOGI(kTag, "INT level after init: %d", gpio_get_level(pin::kTouchInt));
    return ESP_OK;
}

esp_err_t touch_poll(TouchSample &sample)
{
    ESP_RETURN_ON_FALSE(s_device != nullptr, ESP_ERR_INVALID_STATE, kTag, "not initialized");
    sample.fresh = false;
    ++s_stats.polls;
    uint8_t status = 0;
    esp_err_t result = read_registers(kRegStatus, &status, 1);
    if (result != ESP_OK) {
        ++s_stats.errors;
        return result;
    }
    if (status != 0 && s_status_logs_left > 0) {
        --s_status_logs_left;
        ESP_LOGI(kTag, "status 0x%02x", status);
    }
    s_stats.last_status = status;
    if ((status & 0x80U) == 0) {
        return ESP_OK;
    }
    ++s_stats.ready_reports;
    const uint8_t count = status & 0x0FU;
    sample.fresh = true;
    sample.touching = count > 0 && count <= kTouchMaxPoints;
    sample.count = 0;
    if (sample.touching) {
        ++s_stats.touching_reports;
        if (count > 1) {
            ++s_stats.multi_reports;
        }
        // Every finger, so each can be followed by its track ID.
        uint8_t points[kTouchMaxPoints * kPointBytes] = {};
        result = read_registers(kRegPoints, points, count * kPointBytes);
        if (result != ESP_OK) {
            ++s_stats.errors;
            return result;
        }
        for (uint8_t i = 0; i < count; ++i) {
            const uint8_t *p = points + i * kPointBytes;
            TouchPoint &point = sample.points[i];
            point.id = p[0];
            point.raw_x = static_cast<uint16_t>(p[1] | (p[2] << 8));
            point.raw_y = static_cast<uint16_t>(p[3] | (p[4] << 8));
        }
        sample.count = count;
        sample.raw_x = sample.points[0].raw_x;
        sample.raw_y = sample.points[0].raw_y;
    }
    result = write_register(kRegStatus, 0);  // acknowledge the report
    if (result != ESP_OK) {
        ++s_stats.errors;
    }
    return result;
}

TouchStats touch_stats()
{
    TouchStats stats = s_stats;
    stats.int_edges = s_int_edges;
    return stats;
}

void touch_range(uint16_t &max_x, uint16_t &max_y)
{
    max_x = s_max_x;
    max_y = s_max_y;
}

}  // namespace bsp
