#include "pip/pet/engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pip::pet {
namespace {

template <size_t N>
constexpr uint32_t count_of(const char *const (&)[N])
{
    return N;
}

constexpr const char *kTickle[] = {
    "Hee hee, that tickles!",
    "Hehe, stop it!",
    "That's my ticklish spot!",
    "Again? Okay, okay!",
};
constexpr const char *kCurious[] = {
    "I wonder what we'll do today.",
    "What's that you're up to?",
    "I've been thinking about clouds.",
};
constexpr const char *kCheerful[] = {
    "Hi! I'm happy you're here.",
    "Today feels like a good day.",
    "I'm in a bouncy mood!",
};
constexpr const char *kDreamy[] = {
    "I was just daydreaming.",
    "It's nice just sitting here.",
    "Do you think stars get sleepy?",
};
constexpr const char *kSleepy[] = {
    "*yawn* I could use a nap.",
    "I'm a little sleepy.",
};
constexpr const char *kGreat[] = {
    "I'm feeling great!",
    "Best. Day. Ever.",
};

}  // namespace

const char *expression_name(Expression expression)
{
    switch (expression) {
    case Expression::Neutral:
        return "Calm";
    case Expression::Happy:
        return "Happy";
    case Expression::Blink:
        return "Blinking";
    case Expression::Curious:
        return "Curious";
    case Expression::Sleepy:
        return "Sleepy";
    case Expression::Focused:
        return "Focused";
    case Expression::Proud:
        return "Proud";
    }
    return "Calm";
}

const char *trait_name(Trait trait)
{
    switch (trait) {
    case Trait::Curious:
        return "curious";
    case Trait::Cheerful:
        return "cheerful";
    case Trait::Dreamy:
        return "dreamy";
    }
    return "curious";
}

Engine::Engine(state::PetState &state) : state_(state)
{
    pick_resting_line();
}

Trait Engine::trait() const
{
    return static_cast<Trait>(state_.seed % 3);
}

int Engine::baseline_cheer() const
{
    return trait() == Trait::Cheerful ? 78 : 70;
}

int Engine::baseline_energy() const
{
    return trait() == Trait::Dreamy ? 60 : 70;
}

const char *Engine::pick(const char *const *phrases, uint32_t count, uint32_t salt) const
{
    return phrases[(state_.seed + salt) % count];
}

void Engine::nudge(int cheer, int energy)
{
    const int new_cheer = std::clamp(state_.cheer + cheer, 0, state::kMoodMax);
    const int new_energy = std::clamp(state_.energy + energy, 0, state::kMoodMax);
    if (new_cheer != state_.cheer || new_energy != state_.energy) {
        state_.cheer = new_cheer;
        state_.energy = new_energy;
        changed_ = true;
    }
}

void Engine::advance(int64_t now)
{
    if (now <= 0) {
        return;
    }
    if (mood_at_ <= 0 || now <= mood_at_) {
        mood_at_ = std::max(mood_at_, now);
        return;
    }
    const double keep = std::pow(0.5, static_cast<double>(now - mood_at_) / kMoodHalfLifeS);
    const int cheer = static_cast<int>(std::lround(baseline_cheer() + (state_.cheer - baseline_cheer()) * keep));
    const int energy = static_cast<int>(std::lround(baseline_energy() + (state_.energy - baseline_energy()) * keep));
    mood_at_ = now;
    nudge(cheer - state_.cheer, energy - state_.energy);
}

void Engine::wake(int64_t now, uint32_t random_seed)
{
    if (state_.seed == 0) {
        state_.seed = random_seed != 0 ? random_seed : 1;
    }
    if (state_.hatched_at == 0 && now > 0) {
        state_.hatched_at = now;
    }
    ++state_.boots;
    changed_ = true;

    const int64_t away = (now > 0 && state_.last_seen > 0 && now > state_.last_seen) ? now - state_.last_seen : 0;
    mood_at_ = state_.last_seen > 0 ? state_.last_seen : now;
    advance(now);

    welcoming_ = true;
    if (state_.boots <= 1) {
        std::snprintf(line_, sizeof(line_), "Nice to meet you! I'm %s.", state_.name.c_str());
    } else if (away >= 2 * 86400) {
        nudge(+6, 0);
        std::snprintf(line_, sizeof(line_), "I missed you! It's been %d days.", static_cast<int>(away / 86400));
    } else if (away >= 12 * 3600) {
        nudge(+6, 0);
        std::snprintf(line_, sizeof(line_), "I missed you! It's been a while.");
    } else if (away >= 2 * 3600) {
        std::snprintf(line_, sizeof(line_), "Welcome back! It's been %d hours.", static_cast<int>(away / 3600));
    } else if (away >= 3600) {
        std::snprintf(line_, sizeof(line_), "Welcome back! It's been about an hour.");
    } else {
        pick_resting_line();
    }
}

void Engine::pick_resting_line()
{
    const char *line = nullptr;
    if (state_.energy < 30) {
        line = pick(kSleepy, count_of(kSleepy), state_.boots);
    } else if (state_.cheer >= 85) {
        line = pick(kGreat, count_of(kGreat), state_.boots);
    } else {
        switch (trait()) {
        case Trait::Curious:
            line = pick(kCurious, count_of(kCurious), state_.boots);
            break;
        case Trait::Cheerful:
            line = pick(kCheerful, count_of(kCheerful), state_.boots);
            break;
        case Trait::Dreamy:
            line = pick(kDreamy, count_of(kDreamy), state_.boots);
            break;
        }
    }
    std::snprintf(line_, sizeof(line_), "%s", line);
    welcoming_ = false;
}

Expression Engine::resting_expression() const
{
    if (state_.energy < 30) {
        return Expression::Sleepy;
    }
    if (state_.cheer >= 85) {
        return Expression::Happy;
    }
    return Expression::Neutral;
}

Reaction Engine::on_tickle(int64_t now)
{
    advance(now);
    ++state_.tickles;
    changed_ = true;
    nudge(+2, 0);
    return {Expression::Happy, pick(kTickle, count_of(kTickle), state_.tickles)};
}

Reaction Engine::on_focus_started(int64_t now)
{
    advance(now);
    return {Expression::Focused, "Let's focus. I'll stay quiet."};
}

Reaction Engine::on_focus_finished(uint32_t minutes, int64_t now)
{
    advance(now);
    ++state_.focus_sessions;
    state_.focus_minutes += minutes;
    changed_ = true;
    nudge(+8, -10);
    std::snprintf(reaction_, sizeof(reaction_), "We did it! %u minute%s of focus.", static_cast<unsigned>(minutes),
                  minutes == 1 ? "" : "s");
    pick_resting_line();
    return {Expression::Proud, reaction_};
}

Reaction Engine::on_sudoku_solved(uint32_t minutes, int64_t now)
{
    advance(now);
    nudge(+6, -4);
    pick_resting_line();
    // The screen already says how long it took.
    return {Expression::Proud, minutes <= 5 ? "Wow, that was quick!" : "Good thinking! That was fun."};
}

Reaction Engine::on_networks_met(int count, int64_t now)
{
    advance(now);
    state_.networks_met += static_cast<uint32_t>(count);
    changed_ = true;
    nudge(+3, 0);
    if (count == 1) {
        std::snprintf(reaction_, sizeof(reaction_), "Ooh, a network I've never met!");
    } else {
        std::snprintf(reaction_, sizeof(reaction_), "Ooh, %d networks I've never met!", count);
    }
    return {Expression::Curious, reaction_};
}

Reaction Engine::on_disconnect_burst(int64_t now)
{
    advance(now);
    // Curious, not alarmed: an access point restarting looks the same.
    return {Expression::Curious, "Whoa, a burst of disconnects nearby!"};
}

Reaction Engine::on_met_pwnagotchi(int count, int64_t now)
{
    advance(now);
    nudge(+3, 0);  // meeting a wild friend is a treat
    changed_ = true;
    if (count <= 1) {
        std::snprintf(reaction_, sizeof(reaction_), "Ooh, a Pwnagotchi nearby!");
    } else {
        std::snprintf(reaction_, sizeof(reaction_), "Ooh, %d Pwnagotchis nearby!", count);
    }
    return {Expression::Happy, reaction_};
}

Reaction Engine::on_focus_stopped(int64_t now)
{
    advance(now);
    return {Expression::Neutral, "That's okay. Every bit counts."};
}

Reaction Engine::on_break_finished(int64_t now)
{
    advance(now);
    nudge(0, +8);
    pick_resting_line();
    return {Expression::Happy, "Break's over. Ready when you are."};
}

bool Engine::take_changed()
{
    const bool changed = changed_;
    changed_ = false;
    return changed;
}

}  // namespace pip::pet
