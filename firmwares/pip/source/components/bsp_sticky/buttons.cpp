#include "bsp_sticky/buttons.h"

#include "bsp_sticky/pins.h"

namespace bsp {

esp_err_t buttons_init()
{
    gpio_config_t config = {};
    config.pin_bit_mask = (1ULL << pin::kButtonUp) | (1ULL << pin::kButtonDown) | (1ULL << pin::kButtonOk);
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    return gpio_config(&config);
}

uint8_t buttons_read()
{
    uint8_t held = 0;
    if (gpio_get_level(pin::kButtonUp) == 0) {
        held |= kButtonUp;
    }
    if (gpio_get_level(pin::kButtonDown) == 0) {
        held |= kButtonDown;
    }
    if (gpio_get_level(pin::kButtonOk) == 0) {
        held |= kButtonOk;
    }
    return held;
}

}  // namespace bsp
