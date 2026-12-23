#include "pip/input/trackers.h"

#include <algorithm>
#include <cstdlib>
#include <initializer_list>

namespace pip::input {

const char *kind_name(Kind kind)
{
    switch (kind) {
    case Kind::ButtonDown:
        return "ButtonDown";
    case Kind::ButtonClick:
        return "ButtonClick";
    case Kind::ButtonLong:
        return "ButtonLong";
    case Kind::ButtonUp:
        return "ButtonUp";
    case Kind::ButtonsBoth:
        return "ButtonsBoth";
    case Kind::Tap:
        return "Tap";
    case Kind::LongTouch:
        return "LongTouch";
    case Kind::SwipeLeft:
        return "SwipeLeft";
    case Kind::SwipeRight:
        return "SwipeRight";
    case Kind::SwipeUp:
        return "SwipeUp";
    case Kind::SwipeDown:
        return "SwipeDown";
    }
    return "?";
}

const char *button_name(Button button)
{
    switch (button) {
    case Button::Up:
        return "Up";
    case Button::Down:
        return "Down";
    case Button::Ok:
        return "OK";
    }
    return "?";
}

bool is_touch(Kind kind)
{
    return kind >= Kind::Tap;
}

ButtonTracker::ButtonTracker(Button button, uint32_t long_press_ms, uint32_t debounce_ms)
    : button_(button), long_press_ms_(long_press_ms), debounce_ms_(debounce_ms)
{
}

std::optional<Event> ButtonTracker::update(bool held, uint32_t now_ms)
{
    if (held != candidate_) {
        candidate_ = held;
        candidate_since_ = now_ms;
    }
    if (candidate_ != stable_ && now_ms - candidate_since_ >= debounce_ms_) {
        stable_ = candidate_;
        Event event;
        event.button = button_;
        if (stable_) {
            pressed_at_ = now_ms;
            long_fired_ = false;
            event.kind = Kind::ButtonDown;
        } else {
            event.kind = long_fired_ ? Kind::ButtonUp : Kind::ButtonClick;
        }
        return event;
    }
    if (stable_ && !long_fired_ && now_ms - pressed_at_ >= long_press_ms_) {
        long_fired_ = true;
        Event event;
        event.kind = Kind::ButtonLong;
        event.button = button_;
        return event;
    }
    return std::nullopt;
}

void ButtonTracker::ignore_press(uint32_t now_ms)
{
    stable_ = true;
    candidate_ = true;
    candidate_since_ = now_ms;
    pressed_at_ = now_ms;
    long_fired_ = true;
}

ButtonPad::ButtonPad(ButtonTiming timing)
    : up_(Button::Up, timing.up_long_ms, timing.debounce_ms),
      down_(Button::Down, timing.down_long_ms, timing.debounce_ms),
      ok_(Button::Ok, timing.ok_long_ms, timing.debounce_ms),
      both_ms_(timing.both_ms)
{
}

int ButtonPad::update(bool up, bool down, bool ok, uint32_t now_ms, Event *out)
{
    if (!started_) {
        started_ = true;
        // The press that woke Pip, still held: spent, as in Seeed's firmware.
        if (up) {
            up_.ignore_press(now_ms);
        }
        if (down) {
            down_.ignore_press(now_ms);
        }
        if (ok) {
            ok_.ignore_press(now_ms);
        }
        return 0;
    }
    const std::optional<Event> from_up = up_.update(up, now_ms);
    const std::optional<Event> from_down = down_.update(down, now_ms);
    const std::optional<Event> from_ok = ok_.update(ok, now_ms);
    if (up_.held() && down_.held() && !both_) {
        both_ = true;
        both_fired_ = false;
        both_since_ = now_ms;
    }
    int count = 0;
    // Up and Down together are one gesture: only their presses get through.
    for (const std::optional<Event> &event : {from_up, from_down}) {
        if (event && (!both_ || event->kind == Kind::ButtonDown)) {
            out[count++] = *event;
        }
    }
    if (from_ok) {
        out[count++] = *from_ok;
    }
    if (both_) {
        if (!both_fired_ && up_.held() && down_.held() && now_ms - both_since_ >= both_ms_) {
            both_fired_ = true;
            Event event;
            event.kind = Kind::ButtonsBoth;
            event.button = Button::Up;
            out[count++] = event;
        }
        if (!up_.held() && !down_.held()) {
            both_ = false;
        }
    }
    return count;
}

TouchTracker::TouchTracker(TouchConfig config) : config_(config) {}

std::optional<Event> TouchTracker::update(bool touching, int x, int y, uint32_t now_ms)
{
    if (touching && !down_) {
        down_ = true;
        moved_ = false;
        long_fired_ = false;
        start_x_ = last_x_ = x;
        start_y_ = last_y_ = y;
        started_at_ = now_ms;
        return std::nullopt;
    }

    Event event;
    event.x = start_x_;
    event.y = start_y_;
    event.held_ms = static_cast<uint16_t>(std::min<uint32_t>(now_ms - started_at_, 65535));

    if (touching) {
        last_x_ = x;
        last_y_ = y;
        if (std::abs(x - start_x_) > config_.tap_slop || std::abs(y - start_y_) > config_.tap_slop) {
            moved_ = true;
        }
        if (!moved_ && !long_fired_ && now_ms - started_at_ >= config_.long_touch_ms) {
            long_fired_ = true;
            event.kind = Kind::LongTouch;
            return event;
        }
        return std::nullopt;
    }

    if (!down_) {
        return std::nullopt;
    }
    down_ = false;
    if (long_fired_) {
        hold_ms_ = now_ms - started_at_;
        return std::nullopt;
    }
    const int dx = last_x_ - start_x_;
    const int dy = last_y_ - start_y_;
    event.travel = static_cast<uint16_t>(std::max(std::abs(dx), std::abs(dy)));
    if (event.travel >= config_.swipe_distance) {
        if (std::abs(dx) >= std::abs(dy)) {
            event.kind = dx < 0 ? Kind::SwipeLeft : Kind::SwipeRight;
        } else {
            event.kind = dy < 0 ? Kind::SwipeUp : Kind::SwipeDown;
        }
        return event;
    }
    event.kind = Kind::Tap;  // short of a swipe, however much it slid
    return event;
}

uint32_t TouchTracker::take_hold_ms()
{
    const uint32_t held = hold_ms_;
    hold_ms_ = 0;
    return held;
}

MultiTouch::MultiTouch(TouchConfig config) : config_(config)
{
    for (Finger &finger : fingers_) {
        finger.tracker = TouchTracker(config_);
    }
}

int MultiTouch::update(const Contact *contacts, int count, uint32_t now_ms, Event *out)
{
    int made = 0;
    // Fingers that lifted: each ends its own touch.
    for (Finger &finger : fingers_) {
        if (!finger.used) {
            continue;
        }
        bool present = false;
        for (int i = 0; i < count; ++i) {
            present = present || contacts[i].id == finger.id;
        }
        if (present) {
            continue;
        }
        if (const auto event = finger.tracker.update(false, 0, 0, now_ms); event && made < kMaxEvents) {
            out[made++] = *event;
        }
        hold_ms_ = std::max(hold_ms_, finger.tracker.take_hold_ms());
        finger.used = false;
    }
    // Fingers down: each followed by its track ID.
    for (int i = 0; i < count; ++i) {
        Finger *slot = nullptr;
        for (Finger &finger : fingers_) {
            if (finger.used && finger.id == contacts[i].id) {
                slot = &finger;
            }
        }
        if (slot == nullptr) {
            for (Finger &finger : fingers_) {
                if (!finger.used) {
                    slot = &finger;
                    break;
                }
            }
            if (slot == nullptr) {
                continue;  // more fingers than the controller reports
            }
            slot->used = true;
            slot->id = contacts[i].id;
            slot->tracker = TouchTracker(config_);
        }
        if (const auto event = slot->tracker.update(true, contacts[i].x, contacts[i].y, now_ms);
            event && made < kMaxEvents) {
            out[made++] = *event;
        }
    }
    return made;
}

int MultiTouch::down() const
{
    int fingers = 0;
    for (const Finger &finger : fingers_) {
        fingers += finger.used ? 1 : 0;
    }
    return fingers;
}

uint32_t MultiTouch::take_hold_ms()
{
    const uint32_t held = hold_ms_;
    hold_ms_ = 0;
    return held;
}

gfx::Point map_touch(uint16_t raw_x, uint16_t raw_y, uint16_t max_x, uint16_t max_y)
{
    const int rx = std::min<int>(raw_x, max_x);
    const int ry = std::min<int>(raw_y, max_y);
    return {
        (gfx::kScreenWidth - 1) * (max_y - ry) / std::max<int>(max_y, 1),
        (gfx::kScreenHeight - 1) * (max_x - rx) / std::max<int>(max_x, 1),
    };
}

}  // namespace pip::input
