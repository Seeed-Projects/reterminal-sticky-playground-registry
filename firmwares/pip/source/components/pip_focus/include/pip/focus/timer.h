#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The Focus timer (docs/ARCHITECTURE_PLAN.md §4.6): a work session, then an
// optional short break. Times are seconds on one clock the caller chooses
// (wall-clock epoch seconds when the RTC is valid, so a running session
// survives a reboot). Host-buildable.
namespace pip::focus {

enum class Phase : uint8_t {
    Idle,   // nothing running; the duration can be changed
    Work,   // a work session is counting down (or paused)
    Done,   // the work session finished; offer a break
    Break,  // a break is counting down (or paused)
};

enum class Event : uint8_t { None, WorkFinished, BreakFinished };

class Timer {
public:
    static constexpr uint32_t kBreakMinutes = 5;

    Phase phase() const { return phase_; }
    bool paused() const { return paused_; }
    bool counting() const { return (phase_ == Phase::Work || phase_ == Phase::Break) && !paused_; }
    bool active() const { return phase_ == Phase::Work || phase_ == Phase::Break; }

    uint32_t work_minutes() const { return work_minutes_; }
    // Steps through the preset durations (1, 5, 10, ... 90 minutes). Idle only.
    void adjust_minutes(int step);

    void start_work(int64_t now);
    void start_break(int64_t now);
    void pause(int64_t now);
    void resume(int64_t now);
    void stop();    // abandon the current session or break
    void finish();  // leave Done without a break

    // Moves to the next phase when time is up and reports what happened.
    Event update(int64_t now);

    uint32_t remaining_s(int64_t now) const;
    // What the screen shows: whole minutes, rounded up.
    uint32_t minutes_shown(int64_t now) const;
    // The next time the shown minutes or the phase can change; 0 if nothing is counting.
    int64_t next_change(int64_t now) const;
    // Length of the last completed work session, for the reward.
    uint32_t completed_minutes() const { return session_minutes_; }

    std::string to_json(uint32_t seq) const;
    // Validates and loads one stored copy (seq receives its sequence number).
    bool from_json(const std::string &json, uint32_t &seq);

private:
    Phase phase_ = Phase::Idle;
    bool paused_ = false;
    int64_t ends_at_ = 0;              // while counting
    uint32_t remaining_at_pause_ = 0;  // while paused
    uint32_t work_minutes_ = 25;
    uint32_t session_minutes_ = 0;     // length of the session in progress or just completed
};

// Loads the valid copy with the highest seq. Returns its index or -1.
int load_newest(const std::vector<std::string> &copies, Timer &timer, uint32_t &seq);

}  // namespace pip::focus
