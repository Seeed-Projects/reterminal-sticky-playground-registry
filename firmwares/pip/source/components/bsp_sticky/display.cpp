#include "bsp_sticky/display.h"

#include "bsp_sticky/pins.h"
#include "driver/spi_master.h"
#include "epaper2_panel.h"
#include "epaper_panel.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// Stickies ship with one of two panel controllers, SSD1677 or SSD2677.
// At start-up the panel's ID is read (command 0x70) with seeed_epaper2,
// Sticky Bunny 0.1.3's driver, over a 3-wire SPI device at 2 MHz:
//   SSD2677 (ID 0x07): that driver and device stay, as Sticky Bunny runs it.
//   SSD1677 (anything else): it's let go, and the panel gets the driver and
//     10 MHz device Pip has always used for it (components/seeed_epaper).
namespace bsp {
namespace {

constexpr char kTag[] = "bsp_display";
constexpr size_t kMonoStride = kDisplayWidth / 8;
constexpr size_t kGrayStride = kDisplayWidth / 4;
constexpr seeed_epaper_area_t kFullScreen = {0, 0, kDisplayWidth, kDisplayHeight};
constexpr seeed_epaper2_area_t kFullScreen2 = {0, 0, kDisplayWidth, kDisplayHeight};

seeed_epaper_panel_handle_t s_panel = nullptr;    // SSD1677
seeed_epaper2_panel_handle_t s_panel2 = nullptr;  // SSD2677
spi_device_handle_t s_spi_device = nullptr;
PanelController s_controller = PanelController::Unknown;

// Reads the controller's ID and, for an SSD2677, keeps the panel it made.
// Returns the controller found.
esp_err_t probe(PanelController &found)
{
    // As Sticky Bunny configures it: commands and the ID read share the
    // panel's SDA line on GPIO14 (sticky_display_spi_config.h).
    spi_device_interface_config_t device = {};
    device.clock_speed_hz = 2 * 1000 * 1000;
    device.mode = 0;
    device.spics_io_num = pin::kEpdCs;
    device.queue_size = 1;
    device.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_3WIRE | SPI_DEVICE_NO_DUMMY;
    spi_device_handle_t slow = nullptr;
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &device, &slow), kTag, "panel probe device on SPI2");

    seeed_epaper2_panel_config_t panel = {};
    panel.spi_handle = slow;
    panel.pin_cs = pin::kEpdCs;
    panel.pin_dc = pin::kEpdDc;
    panel.pin_rst = pin::kEpdReset;
    panel.pin_busy = pin::kEpdBusy;
    panel.pin_enable = GPIO_NUM_NC;  // power is switched here, not by the driver
    panel.busy_timeout_ms = 10000;
    panel.reset_low_ms = 10;
    panel.reset_high_ms = 10;
    panel.busy_level = 1;  // the driver sets each controller's own after the probe
    panel.busy_level_valid = true;
    panel.enable_level = 1;
    panel.enable_level_valid = true;
    panel.mirror_x = true;
    seeed_epaper2_panel_handle_t made = nullptr;
    esp_err_t result = seeed_epaper2_new_panel(SEEED_EPAPER2_PANEL_SSD1677, &panel, &made);
    seeed_epaper2_panel_model_t model = SEEED_EPAPER2_PANEL_SSD1677;
    if (result == ESP_OK) {
        result = seeed_epaper2_panel_get_model(made, &model);
    }
    if (result == ESP_OK && model == SEEED_EPAPER2_PANEL_SSD2677) {
        s_panel2 = made;
        s_spi_device = slow;
        found = PanelController::Ssd2677;
        return ESP_OK;
    }
    if (made != nullptr) {
        // An SSD1677 has no 0x70 and the line reads 0xFF. Reading its status
        // register (0x2F; bits 1:0 hold its chip ID, 01) shows the readback
        // works on this board, so an SSD2677 here would have answered 0x07.
        uint8_t status = 0;
        const esp_err_t read = seeed_epaper2_panel_read_register8(made, 0x2F, &status);
        ESP_LOGI(kTag, "panel probe: SSD1677 status 0x%02x%s", status,
                 read != ESP_OK              ? " (read failed)"
                 : (status & 0x03) == 0x01 ? " (readback works)"
                                             : " (unexpected: is the readback working?)");
        seeed_epaper2_panel_del(made);
    }
    spi_bus_remove_device(slow);
    found = PanelController::Ssd1677;
    return result;
}

}  // namespace

esp_err_t display_init()
{
    if (s_panel != nullptr || s_panel2 != nullptr) {
        return ESP_OK;
    }

    gpio_config_t power = {};
    power.pin_bit_mask = 1ULL << pin::kEpdEnable;
    power.mode = GPIO_MODE_OUTPUT;
    ESP_RETURN_ON_ERROR(gpio_config(&power), kTag, "panel power pin");
    ESP_RETURN_ON_ERROR(gpio_set_level(pin::kEpdEnable, 1), kTag, "panel power on");
    vTaskDelay(pdMS_TO_TICKS(100));

    spi_bus_config_t bus = {};
    bus.mosi_io_num = pin::kSpiMosi;
    bus.miso_io_num = pin::kSpiMiso;
    bus.sclk_io_num = pin::kSpiClock;
    // Unused data lines must be -1; left at 0 they would claim GPIO0 (sensor SCL).
    bus.quadwp_io_num = -1;
    bus.quadhd_io_num = -1;
    bus.data4_io_num = -1;
    bus.data5_io_num = -1;
    bus.data6_io_num = -1;
    bus.data7_io_num = -1;
    bus.max_transfer_sz = kMonoStride * kDisplayHeight;
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO), kTag, "SPI2 bus");

    PanelController found = PanelController::Unknown;
    const esp_err_t probed = probe(found);
    if (found == PanelController::Ssd2677) {
        s_controller = found;
        ESP_LOGI(kTag, "panel: SSD2677");
        return ESP_OK;
    }
    if (probed != ESP_OK) {
        // The ID couldn't be read; this is the controller Pip always assumed.
        ESP_LOGW(kTag, "panel probe failed (%s); using SSD1677", esp_err_to_name(probed));
    }

    spi_device_interface_config_t device = {};
    device.clock_speed_hz = 10 * 1000 * 1000;
    device.mode = 0;
    device.spics_io_num = pin::kEpdCs;
    device.queue_size = 1;
    ESP_RETURN_ON_ERROR(spi_bus_add_device(SPI2_HOST, &device, &s_spi_device), kTag, "panel on SPI2");

    seeed_epaper_panel_config_t panel = {};
    panel.spi_handle = s_spi_device;
    panel.pin_dc = pin::kEpdDc;
    panel.pin_rst = pin::kEpdReset;
    panel.pin_busy = pin::kEpdBusy;
    panel.pin_enable = GPIO_NUM_NC;  // power is switched here, not by the driver
    panel.busy_timeout_ms = 10000;
    panel.reset_low_ms = 10;
    panel.reset_high_ms = 10;
    panel.busy_level = 1;
    panel.enable_level = 1;
    panel.mirror_x = true;
    ESP_RETURN_ON_ERROR(seeed_epaper_new_panel(SEEED_EPAPER_PANEL_SSD1677, &panel, &s_panel), kTag, "SSD1677 panel");
    s_controller = PanelController::Ssd1677;
    ESP_LOGI(kTag, "panel: SSD1677");
    return ESP_OK;
}

PanelController display_controller()
{
    return s_controller;
}

esp_err_t display_show_mono(const uint8_t *mono, Refresh mode)
{
    ESP_RETURN_ON_FALSE(mode != Refresh::Gray4, ESP_ERR_INVALID_ARG, kTag, "gray4 frame needs display_show_gray4");
    if (s_panel2 != nullptr) {
        return seeed_epaper2_panel_refresh_area(
            s_panel2, &kFullScreen2, mono, kMonoStride, SEEED_EPAPER2_PIXEL_FORMAT_MONO1_MSB,
            mode == Refresh::MonoPartial ? SEEED_EPAPER2_REFRESH_PARTIAL : SEEED_EPAPER2_REFRESH_FULL);
    }
    ESP_RETURN_ON_FALSE(s_panel != nullptr, ESP_ERR_INVALID_STATE, kTag, "display not initialized");
    // SSD1677 applies the partial waveform to the whole panel, so a partial
    // update still sends the complete frame; unchanged pixels stay put.
    return seeed_epaper_panel_refresh_area(
        s_panel, &kFullScreen, mono, kMonoStride, SEEED_EPAPER_PIXEL_FORMAT_MONO1_MSB,
        mode == Refresh::MonoPartial ? SEEED_EPAPER_REFRESH_PARTIAL : SEEED_EPAPER_REFRESH_FULL);
}

esp_err_t display_show_gray4(const uint8_t *gray)
{
    if (s_panel2 != nullptr) {
        ESP_RETURN_ON_ERROR(seeed_epaper2_panel_write_bitmap_gray4(s_panel2, &kFullScreen2, gray, kGrayStride), kTag,
                            "write gray4 frame");
        return seeed_epaper2_panel_commit(s_panel2, &kFullScreen2, SEEED_EPAPER2_REFRESH_GRAY4);
    }
    ESP_RETURN_ON_FALSE(s_panel != nullptr, ESP_ERR_INVALID_STATE, kTag, "display not initialized");
    ESP_RETURN_ON_ERROR(seeed_epaper_panel_write_bitmap_gray4(s_panel, &kFullScreen, gray, kGrayStride), kTag,
                        "write gray4 frame");
    return seeed_epaper_panel_commit(s_panel, &kFullScreen, SEEED_EPAPER_REFRESH_GRAY4);
}

esp_err_t display_sleep()
{
    if (s_panel2 != nullptr) {
        ESP_RETURN_ON_ERROR(seeed_epaper2_panel_sleep(s_panel2), kTag, "panel sleep");
        return gpio_set_level(pin::kEpdEnable, 0);
    }
    ESP_RETURN_ON_FALSE(s_panel != nullptr, ESP_ERR_INVALID_STATE, kTag, "display not initialized");
    ESP_RETURN_ON_ERROR(seeed_epaper_panel_sleep(s_panel), kTag, "panel sleep");
    return gpio_set_level(pin::kEpdEnable, 0);
}

}  // namespace bsp
