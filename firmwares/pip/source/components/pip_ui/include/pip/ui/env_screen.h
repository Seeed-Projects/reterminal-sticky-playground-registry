#pragma once

#include <cstdint>

#include "pip/env/history.h"
#include "pip/env/weather.h"
#include "pip/gfx/canvas.h"
#include "pip/state/zone.h"
#include "pip/ui/hit.h"

namespace pip::ui {

inline constexpr int kTargetEnvRefresh = 600;
inline constexpr int kTargetEnvPlace = 601;  // open the phone page to choose the place
inline constexpr int kTargetEnvPhoneStop = 602;
inline constexpr int kTargetEnvHistory = 603;  // the past day's indoor readings

struct EnvView {
    const env::Indoor *indoor = nullptr;
    const env::Weather *weather = nullptr;
    env::Units units = env::Units::Celsius;  // for the indoor reading
    const char *place = "";                  // "" when none is set
    const char *problem = "";                // the last weather fetch's problem
    bool updating = false;                   // a sync is running
    bool wifi_saved = false;
    int64_t now = 0;                         // epoch seconds; 0 when the clock is unknown
    state::Zone zone;                        // for showing times
    bool twelve_hour = false;
    const env::History *history = nullptr;   // nullptr: no history kept
    bool show_history = false;               // the past day instead of now
    // The phone page, for choosing the place.
    bool phone_open = false;
    bool phone_joining = false;
    const char *address = "";
    const char *pin = "";
};

// The Environment tool: indoor temperature and humidity on the left, the
// weather for the chosen place on the right, credited to Open-Meteo. Its
// second view charts the past day's indoor readings.
void draw_env_content(gfx::Canvas &canvas, const EnvView &view, HitList &targets);

}  // namespace pip::ui
