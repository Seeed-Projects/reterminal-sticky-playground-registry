#pragma once

#include <cstdint>

#include "pip/pet/expression.h"
#include "pip/state/pet_state.h"

// Pip's behaviour on top of PetState (docs/ARCHITECTURE_PLAN.md §3.11).
//
// Times are wall-clock epoch seconds; 0 means the clock is unknown, which
// turns off anything that depends on real elapsed time. Mood is two levels,
// cheer and energy, that drift back toward the personality's baseline over
// hours. Nothing here ever punishes absence: time away only ever produces a
// welcome.
namespace pip::pet {

enum class Trait : uint8_t { Curious, Cheerful, Dreamy };
const char *trait_name(Trait trait);

struct Reaction {
    Expression face = Expression::Neutral;
    const char *line = "";
};

class Engine {
public:
    static constexpr int64_t kMoodHalfLifeS = 3 * 3600;

    explicit Engine(state::PetState &state);

    // Call once at boot. Assigns the personality seed and hatch time on the
    // first run, lets the mood drift over the time since last_seen, counts
    // the boot, and picks the greeting.
    void wake(int64_t now, uint32_t random_seed);

    // Lets mood drift toward the baseline up to `now`.
    void advance(int64_t now);

    Reaction on_tickle(int64_t now);
    Reaction on_focus_started(int64_t now);
    Reaction on_focus_finished(uint32_t minutes, int64_t now);
    Reaction on_focus_stopped(int64_t now);
    Reaction on_break_finished(int64_t now);
    Reaction on_sudoku_solved(uint32_t minutes, int64_t now);
    Reaction on_networks_met(int count, int64_t now);  // Wi-Fi networks new to Pip
    Reaction on_disconnect_burst(int64_t now);         // many deauth or disassoc frames while listening
    Reaction on_met_pwnagotchi(int count, int64_t now); // a Pwnagotchi heard over Wi-Fi while listening

    Trait trait() const;
    Expression resting_expression() const;
    const char *line() const { return line_; }  // what Pip says when nothing is happening
    // The line is a welcome (meeting, or back after an hour or more), not a
    // resting line: a holiday's line waits until it has been said.
    bool welcoming() const { return welcoming_; }
    // Notes the local day (yyyymmdd) a holiday tune played, so it plays once.
    void tune_played(uint32_t day)
    {
        state_.tune_day = day;
        changed_ = true;
    }
    const state::PetState &state() const { return state_; }

    // True if the durable state changed since the last call (the caller saves it).
    bool take_changed();

private:
    int baseline_cheer() const;
    int baseline_energy() const;
    void nudge(int cheer, int energy);
    void pick_resting_line();
    const char *pick(const char *const *phrases, uint32_t count, uint32_t salt) const;

    state::PetState &state_;
    int64_t mood_at_ = 0;
    bool changed_ = false;
    char line_[160] = {};
    bool welcoming_ = false;
    char reaction_[120] = {};
};

}  // namespace pip::pet
