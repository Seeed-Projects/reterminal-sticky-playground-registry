#pragma once

#include <cstdint>

#include "pip/gfx/canvas.h"
#include "pip/social/encounters.h"
#include "pip/ui/hit.h"

namespace pip::ui {

// Nearby tool targets (plan §4.2, Stage 1). 1300-1309 are free below the
// Images tool (1200-1224) and above the Reader (1160s).
inline constexpr int kTargetNearbyDiscoverable = 1300;  // opt-in advertising on/off
inline constexpr int kTargetNearbyLook = 1301;          // a "look around" scan
inline constexpr int kTargetNearbyReset = 1302;         // new identity (asks first)
inline constexpr int kTargetNearbyResetYes = 1303;
inline constexpr int kTargetNearbyResetNo = 1304;

struct NearbyView {
    uint64_t pip_id = 0;
    bool discoverable = false;     // Pip is advertising (opt-in)
    bool scanning = false;         // a look-around is running
    uint32_t heard = 0;            // Pips heard in the scan running/just finished
    const social::Encounters *met = nullptr;
    int64_t now = 0;               // epoch seconds, 0 when the clock is unknown
    bool confirm_reset = false;    // the "new identity?" question is up
};

// The Nearby tool (plan §4.2, Stage 1 "Pip meets Pip"): Pip's own social
// identity, an opt-in discoverability switch, a "Look around" BLE scan, and the
// Pips met so far. 2.4 GHz BLE; Pip only transmits its own opt-in advertisement.
void draw_nearby_content(gfx::Canvas &canvas, const NearbyView &view, HitList &targets);

}  // namespace pip::ui
