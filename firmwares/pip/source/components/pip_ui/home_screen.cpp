#include "pip/ui/home_screen.h"

#include <cstdio>

#include "pip/gfx/fonts.h"
#include "pip/ui/chrome.h"

namespace pip::ui {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;

namespace {

// Portrait (plan §3.16): Pip above, the conversation below.
void draw_home_portrait(Canvas &canvas, const HomeModel &model, HitList &targets)
{
    const Rect area = content_area(canvas);
    const int pip_x = canvas.width() / 2;
    const int pip_y = area.y + 168;
    draw_holiday_scene(canvas, pip_x, pip_y, area.y, model.occasion);
    draw_pip(canvas, pip_x, pip_y, model.expression, model.outfit);
    targets.add(kTargetPip, {pip_x - 120, pip_y - 110, 240, 210});
    char caption[48];
    std::snprintf(caption, sizeof(caption), "%s · %s", model.pet_name, expression_name(model.expression));
    draw_text_centered(canvas, area, area.y + 318, caption, fonts::ui_sans_20, Gray::Black);

    constexpr int kSide = 32;
    const int text_w = canvas.width() - 2 * kSide;
    const int bottom = tab_top(canvas);
    canvas.draw_text(kSide, area.y + 400, fit_text(model.headline, fonts::ui_sans_bold_40, text_w).c_str(),
                     fonts::ui_sans_bold_40, Gray::Black);
    canvas.draw_wrapped(kSide, area.y + 446, text_w, 3, model.speech, fonts::ui_sans_26, Gray::Black);
    const int button_w = (text_w - 16) / 2;
    const Rect primary = {kSide, bottom - 28 - 64, button_w, 64};
    const Rect secondary = {kSide + button_w + 16, primary.y, button_w, 64};
    draw_button(canvas, primary, model.primary_action, true);
    draw_button(canvas, secondary, model.secondary_action, false);
    targets.add(kTargetPrimary, {primary.x - 8, primary.y - 12, primary.w + 16, primary.h + 24});
    targets.add(kTargetSecondary, {secondary.x - 8, secondary.y - 12, secondary.w + 16, secondary.h + 24});
}

}  // namespace

void draw_home_content(Canvas &canvas, const HomeModel &model, HitList &targets)
{
    if (is_portrait(canvas)) {
        draw_home_portrait(canvas, model, targets);
        return;
    }
    // Companion: Pip on the left, a caption beneath.
    const Rect stage = {0, kStatusHeight, 380, kTabTop - kStatusHeight};
    const int pip_x = stage.x + stage.w / 2;
    const int pip_y = stage.y + 182;
    draw_holiday_scene(canvas, pip_x, pip_y, kStatusHeight, model.occasion);
    draw_pip(canvas, pip_x, pip_y, model.expression, model.outfit);
    targets.add(kTargetPip, {pip_x - 120, pip_y - 110, 240, 210});
    char caption[48];
    std::snprintf(caption, sizeof(caption), "%s · %s", model.pet_name, expression_name(model.expression));
    draw_text_centered(canvas, stage, kTabTop - 18, caption, fonts::ui_sans_20, Gray::Black);

    // Conversation on the right.
    const int text_x = 404;
    const int text_w = canvas.width() - text_x - 28;
    canvas.draw_text(text_x, 128, fit_text(model.headline, fonts::ui_sans_bold_40, text_w).c_str(), fonts::ui_sans_bold_40,
                     Gray::Black);
    canvas.draw_wrapped(text_x, 176, text_w, 3, model.speech, fonts::ui_sans_26, Gray::Black);
    const Rect primary = {text_x, 298, 180, 64};
    const Rect secondary = {text_x + 196, 298, 172, 64};
    draw_button(canvas, primary, model.primary_action, true);
    draw_button(canvas, secondary, model.secondary_action, false);
    // A little slack around buttons for fingers; the gap between them stays split.
    targets.add(kTargetPrimary, {primary.x - 8, primary.y - 12, primary.w + 16, primary.h + 24});
    targets.add(kTargetSecondary, {secondary.x - 8, secondary.y - 12, secondary.w + 16, secondary.h + 24});
}

void draw_placeholder_content(Canvas &canvas, const char *title, const char *body)
{
    canvas.draw_text(48, kStatusHeight + 84, title, fonts::ui_sans_bold_40, Gray::Black);
    canvas.draw_wrapped(48, kStatusHeight + 140, canvas.width() - 96, 4, body, fonts::ui_sans_26, Gray::Black);
    canvas.draw_text(48, kTabTop - 32, "Swipe or use Up/Down + OK to move between tabs.", fonts::ui_sans_20,
                     Gray::Black);
}

}  // namespace pip::ui
