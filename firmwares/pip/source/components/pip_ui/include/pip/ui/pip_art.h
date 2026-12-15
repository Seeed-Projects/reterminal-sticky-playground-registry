#pragma once

#include <cstdint>

#include "pip/gfx/canvas.h"
#include "pip/pet/expression.h"
#include "pip/pet/outfit.h"

namespace pip::ui {

using Expression = pet::Expression;
using pet::expression_name;

using Outfit = pet::Outfit;

// Draws Pip in 1-bit art centered on (cx, cy). The figure spans about
// 240 x 300 px, antennae included; an outfit (plan §3.11) adds up to 76 px
// above the head (to cy - 160) and stays black and white.
void draw_pip(gfx::Canvas &canvas, int cx, int cy, Expression expression, Outfit outfit = Outfit::None);

// The scene around Pip on the Companion page for an occasion (plan §3.11;
// more pizazz, 2026-11-20): a garland across the top of the page from `top`
// (about 44 px deep, none over Pip's head), a piece in each bottom corner by
// Pip's feet (a cake and a gift, a ghost and a jack-o'-lantern, a tree and a
// snowman...), and a few sprinkles beside Pip. Black and white; apart from
// the garland, within about 190 px of cx and from cy - 170 to cy + 110.
void draw_holiday_scene(gfx::Canvas &canvas, int cx, int cy, int top, pet::Occasion occasion);

// The sleep screen's picture: Pip snoozing in its round bed under a quilt,
// paws on the blanket's edge, with a sleepy moon, stars and z's drifting up.
// In four grays (send it as a Picture); about 400 x 460 px with Pip's body
// centered on (cx, cy).
void draw_snoozing_pip(gfx::Canvas &canvas, int cx, int cy, Outfit outfit = Outfit::None);

}  // namespace pip::ui
