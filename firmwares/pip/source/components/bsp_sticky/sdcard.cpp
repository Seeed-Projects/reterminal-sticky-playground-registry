#include "bsp_sticky/sdcard.h"

#include "bsp_sticky/pins.h"
#include "driver/sdspi_host.h"
#include "esp_check.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdmmc_cmd.h"

// microSD on the shared SPI2 bus: CS GPIO8, power enable GPIO10 (high = on),
// card detect GPIO11 (low = inserted). The 100 ms power-up delay follows the
// Seeed demo.
//
// An inserted card must stay powered while the panel is in use: an unpowered
// card loads the shared SPI lines, and the panel then stops refreshing (seen
// on our unit: "full" refreshes returned after 274 ms, with no BUSY). Like the
// demo, power is only cut when no card is present; deep sleep cuts it
// together with the panel.
namespace bsp {
namespace {

constexpr char kTag[] = "bsp_sd";
sdmmc_card_t *s_card = nullptr;

void set_power(bool on)
{
    gpio_set_level(pin::kSdEnable, on ? 1 : 0);
}

}  // namespace

bool sd_card_present()
{
    gpio_config_t detect = {};
    detect.pin_bit_mask = 1ULL << pin::kSdDetect;
    detect.mode = GPIO_MODE_INPUT;
    detect.pull_up_en = GPIO_PULLUP_ENABLE;
    gpio_config(&detect);
    return gpio_get_level(pin::kSdDetect) == 0;
}

esp_err_t sd_mount()
{
    if (s_card != nullptr) {
        return ESP_OK;
    }
    ESP_RETURN_ON_FALSE(sd_card_present(), ESP_ERR_NOT_FOUND, kTag, "no card");
    gpio_set_level(pin::kSdCs, 1);
    set_power(true);
    vTaskDelay(pdMS_TO_TICKS(100));

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.host_id = SPI2_HOST;
    slot.gpio_cs = pin::kSdCs;
    slot.gpio_cd = GPIO_NUM_NC;
    slot.gpio_wp = GPIO_NUM_NC;
    esp_vfs_fat_sdmmc_mount_config_t mount = {};
    mount.format_if_mount_failed = false;  // never format someone's card
    mount.max_files = 4;
    mount.allocation_unit_size = 16 * 1024;
    const esp_err_t result = esp_vfs_fat_sdspi_mount(kSdMountPoint, &host, &slot, &mount, &s_card);
    if (result != ESP_OK) {
        s_card = nullptr;
        ESP_LOGW(kTag, "mount failed: %s", esp_err_to_name(result));
    }
    return result;
}

void sd_unmount()
{
    if (s_card != nullptr) {
        esp_vfs_fat_sdcard_unmount(kSdMountPoint, s_card);
        s_card = nullptr;
    }
    gpio_set_level(pin::kSdCs, 1);
    if (!sd_card_present()) {
        set_power(false);  // nothing to load the bus; keep an inserted card powered (see above)
    }
}

esp_err_t sd_usage(uint64_t &total_bytes, uint64_t &free_bytes)
{
    ESP_RETURN_ON_FALSE(s_card != nullptr, ESP_ERR_INVALID_STATE, kTag, "not mounted");
    return esp_vfs_fat_info(kSdMountPoint, &total_bytes, &free_bytes);
}

}  // namespace bsp
