#pragma once

#include <cstdint>

#include "esp_err.h"

namespace bsp {

inline constexpr uint16_t kDisplayWidth = 800;
inline constexpr uint16_t kDisplayHeight = 480;

enum class Refresh : uint8_t {
    MonoFull,     // black/white waveform, whole panel flashes; clears ghosting
    MonoPartial,  // black/white, only changed pixels move; ghosting accumulates
    Gray4,        // four gray levels, full refresh
};

// Powers the panel and initializes SPI2, which the SD card shares.
// Powers the panel, starts the shared SPI2 bus and works out which panel
// controller is fitted (display.cpp): SSD1677 or SSD2677.
esp_err_t display_init();

enum class PanelController : uint8_t { Unknown, Ssd1677, Ssd2677 };
PanelController display_controller();  // after display_init()

// Frames are in panel orientation. The panel is mounted rotated 180 degrees;
// pip::gfx::rotate180_to_mono() and rotate180_2bpp() produce these layouts.
//
// mono: 1 bit per pixel, MSB first, 1 = white. mode must be MonoFull or MonoPartial.
esp_err_t display_show_mono(const uint8_t *mono, Refresh mode);

// gray: 2 bits per pixel, MSB first, 0 = black ... 3 = white.
esp_err_t display_show_gray4(const uint8_t *gray);

// Puts the controller to sleep and removes panel power. The image stays visible.
esp_err_t display_sleep();

}  // namespace bsp
