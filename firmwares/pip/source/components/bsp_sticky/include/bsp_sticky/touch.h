#pragma once

#include <cstdint>

#include "esp_err.h"

namespace bsp {

// One finger in a GT911 report.
struct TouchPoint {
    uint8_t id = 0;      // the controller's track ID: a finger keeps it while it stays down
    uint16_t raw_x = 0;  // controller coordinates (portrait, see pip::input::map_touch)
    uint16_t raw_y = 0;
};
inline constexpr int kTouchMaxPoints = 5;  // the GT911 reports up to five (its config's touch number)

// One poll of the GT911. `fresh` is false when the controller had no new
// report; the previous touch state still applies then. Every finger down is
// in `points`, so two people touching at once are told apart.
struct TouchSample {
    bool fresh = false;
    bool touching = false;
    uint16_t raw_x = 0;  // the first point's, for logging
    uint16_t raw_y = 0;
    uint8_t count = 0;   // points[0..count)
    TouchPoint points[kTouchMaxPoints];
};

// Powers the GT911 on I2C0, resets it to address 0x14, checks its product ID
// and reads its coordinate range.
esp_err_t touch_init();

esp_err_t touch_poll(TouchSample &sample);

// Controller coordinate range read at init (2048 x 2048 on our unit).
void touch_range(uint16_t &max_x, uint16_t &max_y);

// Bring-up counters for diagnosing the controller.
struct TouchStats {
    uint32_t polls = 0;
    uint32_t ready_reports = 0;     // status bit 7 set
    uint32_t touching_reports = 0;  // ready with at least one point
    uint32_t multi_reports = 0;     // ready with two or more points
    uint32_t errors = 0;
    uint32_t int_edges = 0;         // INT pin transitions; the GT911 pulses INT per report
    uint8_t last_status = 0;
};
TouchStats touch_stats();

}  // namespace bsp
