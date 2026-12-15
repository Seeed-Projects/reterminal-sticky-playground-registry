#pragma once

#include <cstdint>

namespace bsp {

enum class WakeReason : uint8_t { PowerOn, Button, Timer, Other };

const char *wake_reason_name(WakeReason reason);

// Why this boot happened. For a button wake, `buttons` receives the
// kButtonUp/kButtonDown/kButtonOk flags of the buttons that woke the chip.
WakeReason wake_reason(uint8_t &buttons);

// True while USB power is in (GPIO9 high: spike F7 used it to wait for USB to
// be unplugged). Configures the pin on first use, so quick timer wakes that
// skip board_init() can ask too.
bool external_power();

// Waits for the buttons to be released, powers down the panel, touch, mic,
// SD and buzzer, keeps the board's power latch held, arms a wake on any
// button (and on a timer when timer_wakeup_s > 0), then enters deep sleep.
// The e-paper keeps showing its last image. Waking restarts the firmware.
// Call bsp::display_sleep() first.
[[noreturn]] void deep_sleep(uint32_t timer_wakeup_s);

}  // namespace bsp
