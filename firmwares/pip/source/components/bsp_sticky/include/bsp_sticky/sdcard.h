#pragma once

#include <cstdint>

#include "esp_err.h"

namespace bsp {

inline constexpr char kSdMountPoint[] = "/sdcard";

bool sd_card_present();

// Powers the microSD card and mounts its FAT file system at /sdcard on SPI2,
// which display_init() creates and the panel shares. Until the storage
// service arbitrates the bus (spike F1), only use the card while the panel
// is not refreshing.
esp_err_t sd_mount();

// Unmounts the card. An inserted card stays powered: unpowered, it loads the
// shared SPI lines and the panel stops refreshing. Deep sleep powers it down.
void sd_unmount();

// Slow on large cards: the first call scans the whole FAT (about 7 s on a
// 30 GB card). Keep it off the boot path.
esp_err_t sd_usage(uint64_t &total_bytes, uint64_t &free_bytes);

}  // namespace bsp
