#pragma once

#include "pip/gfx/canvas.h"
#include "pip/ui/hit.h"
#include "pip/ui/pip_art.h"

namespace pip::ui {

// Target ids on the Companion home content.
inline constexpr int kTargetPip = 1;
inline constexpr int kTargetPrimary = 2;
inline constexpr int kTargetSecondary = 3;

struct HomeModel {
    const char *pet_name = "Pip";
    Expression expression = Expression::Neutral;
    const char *headline = "";
    const char *speech = "";
    const char *primary_action = "";
    const char *secondary_action = "";
    // Around a holiday (plan §3.11): what Pip wears, and the scene around it.
    Outfit outfit = Outfit::None;
    pet::Occasion occasion = pet::Occasion::None;
};

// Draws the Companion content area (between status strip and tabs) and
// records its targets in focus order.
void draw_home_content(gfx::Canvas &canvas, const HomeModel &model, HitList &targets);

// Content for tabs whose tools don't exist yet.
void draw_placeholder_content(gfx::Canvas &canvas, const char *title, const char *body);

}  // namespace pip::ui
