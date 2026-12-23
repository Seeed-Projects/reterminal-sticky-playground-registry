#pragma once

#include <cstdint>

namespace pip::input {

enum class Button : uint8_t { Up, Down, Ok };

enum class Kind : uint8_t {
    ButtonDown,   // pressed (after debounce)
    ButtonClick,  // released before the long-press time
    ButtonLong,   // still held at the long-press time; fires once
    ButtonUp,     // released after a long press
    ButtonsBoth,  // Up and Down held together long enough (ButtonPad); fires once
    Tap,
    LongTouch,
    SwipeLeft,
    SwipeRight,
    SwipeUp,
    SwipeDown,
};

struct Event {
    Kind kind = Kind::Tap;
    Button button = Button::Ok;  // button events only
    int x = 0;                   // touch events: where the touch started, screen coordinates
    int y = 0;
    uint16_t travel = 0;         // touch events: how far it moved, px (the larger axis)
    uint16_t held_ms = 0;        // touch events: how long the finger was down
};

const char *kind_name(Kind kind);
const char *button_name(Button button);
bool is_touch(Kind kind);

}  // namespace pip::input
