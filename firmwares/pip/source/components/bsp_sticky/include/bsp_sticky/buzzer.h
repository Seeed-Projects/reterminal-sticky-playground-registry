#pragma once

#include <cstddef>
#include <cstdint>

#include "esp_err.h"

namespace bsp {

// One step of a buzzer pattern. hz = 0 is a rest.
struct Tone {
    uint16_t hz;
    uint16_t ms;
};

// Passive buzzer on GPIO48, driven by LEDC PWM at 25% duty (as the Seeed demo
// does). Patterns play on a small task, so callers never block.
esp_err_t buzzer_init();

// Queues a pattern of up to 8 tones; a pattern already playing finishes first.
esp_err_t buzzer_play(const Tone *tones, size_t count);

}  // namespace bsp
