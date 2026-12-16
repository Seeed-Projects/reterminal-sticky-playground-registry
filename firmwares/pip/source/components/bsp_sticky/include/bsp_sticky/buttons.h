#pragma once

#include <cstdint>

#include "esp_err.h"

namespace bsp {

// Bit flags returned by buttons_read(); a set bit means the button is held.
inline constexpr uint8_t kButtonUp = 1U << 0;
inline constexpr uint8_t kButtonDown = 1U << 1;
inline constexpr uint8_t kButtonOk = 1U << 2;

// Configures the three buttons as inputs with pull-ups (they are active low).
esp_err_t buttons_init();

// Raw, undebounced button state.
uint8_t buttons_read();

}  // namespace bsp
