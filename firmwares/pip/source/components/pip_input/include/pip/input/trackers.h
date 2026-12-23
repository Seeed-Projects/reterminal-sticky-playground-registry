#pragma once

#include <cstdint>
#include <optional>

#include "pip/gfx/canvas.h"
#include "pip/input/event.h"

namespace pip::input {

// Debounces one button and classifies click versus long press. Call update()
// on every poll with the raw level; it returns at most one event per call.
class ButtonTracker {
public:
    ButtonTracker(Button button, uint32_t long_press_ms, uint32_t debounce_ms = 20);

    std::optional<Event> update(bool held, uint32_t now_ms);

    // Takes a press already under way as spent: no long press, and letting go
    // gives ButtonUp rather than a click. For the press that woke Pip.
    void ignore_press(uint32_t now_ms);

    bool held() const { return stable_; }

private:
    Button button_;
    uint32_t long_press_ms_;
    uint32_t debounce_ms_;
    bool stable_ = false;
    bool candidate_ = false;
    uint32_t candidate_since_ = 0;
    uint32_t pressed_at_ = 0;
    bool long_fired_ = false;
};

// Pip's three buttons together, laid out as Seeed's own firmware has them
// (the user's choice, 2026-11-20): hold OK to talk, a short OK press goes
// home, hold Up and Down together to sleep. update() gives each button's
// own events, plus ButtonsBoth once Up and Down have been held together for
// `both_ms`. From the moment both are down until both are let go, neither
// gives a click, long press or release of its own, so the gesture never
// turns a page or steps back on the way. A button already held at the first
// poll (the press that woke Pip) is spent: it does nothing until let go.
struct ButtonTiming {
    uint32_t up_long_ms = 800;     // back
    uint32_t down_long_ms = 800;   // nothing yet
    uint32_t ok_long_ms = 500;     // hold to talk
    uint32_t both_ms = 2000;       // sleep
    uint32_t debounce_ms = 20;
};

class ButtonPad {
public:
    static constexpr int kMaxEvents = 4;

    explicit ButtonPad(ButtonTiming timing = {});

    // Feeds one poll of the raw levels; writes up to kMaxEvents events to
    // `out` and returns how many.
    int update(bool up, bool down, bool ok, uint32_t now_ms, Event *out);

private:
    ButtonTracker up_;
    ButtonTracker down_;
    ButtonTracker ok_;
    uint32_t both_ms_;
    bool started_ = false;
    bool both_ = false;        // Up and Down are (or were) down together
    bool both_fired_ = false;
    uint32_t both_since_ = 0;
};

struct TouchConfig {
    int tap_slop = 24;         // max travel for a long touch, px
    int swipe_distance = 100;  // min travel for a swipe, px
    // A long touch is a whole second (the user's choice, 2026-12-15): at
    // 700 ms deliberate taps on the slow e-paper screen became the life
    // counter's ±10. Only the life counter acts on it.
    uint32_t long_touch_ms = 1000;
};

// Classifies one finger's touch into tap, long touch or swipe. Call update()
// on every poll with the latest known state. A touch that slides but stays
// short of a swipe is still a tap where it began: Pip has nothing to drag,
// and quick taps slide (dropping them lost life counter taps).
class TouchTracker {
public:
    explicit TouchTracker(TouchConfig config = {});

    std::optional<Event> update(bool touching, int x, int y, uint32_t now_ms);
    bool down() const { return down_; }
    // How long the last touch that became a long touch stayed down, once
    // (0 when none ended since the last call): diagnostics.
    uint32_t take_hold_ms();

private:
    TouchConfig config_;
    uint32_t hold_ms_ = 0;
    bool down_ = false;
    bool moved_ = false;
    bool long_fired_ = false;
    int start_x_ = 0;
    int start_y_ = 0;
    int last_x_ = 0;
    int last_y_ = 0;
    uint32_t started_at_ = 0;
};

// One finger in one report, in screen coordinates.
struct Contact {
    uint8_t id = 0;  // the touch controller's track ID: a finger keeps it while down
    int x = 0;
    int y = 0;
};

// Several fingers at once (the GT911 reports up to five), each classified by
// its own TouchTracker, keyed by its track ID. Two players tapping together
// give two taps, rather than one finger that jumps across the screen (a
// "swipe") or stays down through both (a long touch).
class MultiTouch {
public:
    static constexpr int kMaxFingers = 5;
    static constexpr int kMaxEvents = kMaxFingers;

    explicit MultiTouch(TouchConfig config = {});

    // Feeds the fingers down now (none when count is 0: all lifted), on every
    // poll; writes up to kMaxEvents events to `out` and returns how many.
    // Fingers that lifted come first.
    int update(const Contact *contacts, int count, uint32_t now_ms, Event *out);
    int down() const;  // fingers down now
    // The longest a finger stayed down after a long touch, since the last
    // call (0 when none ended): diagnostics.
    uint32_t take_hold_ms();

private:
    struct Finger {
        bool used = false;
        uint8_t id = 0;
        TouchTracker tracker;
    };
    TouchConfig config_;
    Finger fingers_[kMaxFingers];
    uint32_t hold_ms_ = 0;
};

// GT911 coordinates to screen coordinates. The controller reports in portrait
// with both axes inverted relative to the 800 x 480 landscape canvas
// (derived from the Seeed demo's transform; checked on our unit in Phase 1).
gfx::Point map_touch(uint16_t raw_x, uint16_t raw_y, uint16_t max_x, uint16_t max_y);

}  // namespace pip::input
