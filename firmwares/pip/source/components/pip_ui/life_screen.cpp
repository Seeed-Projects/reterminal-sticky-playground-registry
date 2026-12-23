#include "pip/ui/life_screen.h"

#include <algorithm>
#include <cstdio>
#include <limits>

#include "pip/gfx/fonts.h"
#include "pip/ui/chrome.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;
namespace st = state;

constexpr int kDivider = 4;
constexpr int kRowHeight = (gfx::kScreenHeight - kDivider) / 2;  // 238
constexpr int kColumnWidth = (gfx::kScreenWidth - kDivider) / 2;  // 398
constexpr int kBottomY = kRowHeight + kDivider;
constexpr int kRightX = kColumnWidth + kDivider;
constexpr int kPortraitRowHeight = (gfx::kScreenWidth - kDivider) / 2;  // 398

// The Menu pill, in the middle of the screen whichever way it's drawn.
Rect menu_pill(const Canvas &canvas)
{
    return {canvas.width() / 2 - 60, canvas.height() / 2 - 26, 120, 52};
}

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, box);
}

// One player's panel, the right way up for them: their name, the − and +
// sides, the total, and the running change under it.
void draw_panel(Canvas &canvas, const Rect &r, int player, int life, int recent)
{
    char text[24];
    std::snprintf(text, sizeof(text), "Player %d", player + 1);
    // A half-width panel's inner corner is under the Menu button: its name goes in the middle.
    if (r.w >= canvas.width()) {
        canvas.draw_text(r.x + 20, r.y + 34, text, fonts::ui_sans_bold_22, Gray::Black);
    } else {
        draw_text_centered(canvas, r, r.y + 34, text, fonts::ui_sans_bold_22, Gray::Black);
    }
    const int cy = r.y + r.h / 2 - 6;
    canvas.fill_rect({r.x + 34, cy - 4, 44, 8}, Gray::Black);  // −
    canvas.fill_rect({r.x + r.w - 78, cy - 4, 44, 8}, Gray::Black);  // +
    canvas.fill_rect({r.x + r.w - 60, cy - 22, 8, 44}, Gray::Black);
    std::snprintf(text, sizeof(text), "%d", life);
    // Very long totals ("-120") would reach the − and + marks in a half-width panel.
    const bool fits = gfx::text_width(fonts::ui_digits_120, text) <= r.w - 180;
    draw_text_centered(canvas, r, fits ? cy + 44 : cy + 14, text, fits ? fonts::ui_digits_120 : fonts::ui_sans_bold_40,
                       Gray::Black);
    if (recent != 0) {
        std::snprintf(text, sizeof(text), "%+d", recent);
        draw_text_centered(canvas, r, r.y + r.h - 18, text, fonts::ui_sans_bold_40, Gray::Black);
    }
}

}  // namespace

void LifeScreen::layout(int players, Panel *out, bool portrait)
{
    if (portrait) {
        // Only two: one at each short end, facing each other.
        out[0] = {{0, kPortraitRowHeight + kDivider, gfx::kScreenHeight, kPortraitRowHeight}, false};
        out[1] = {{0, 0, gfx::kScreenHeight, kPortraitRowHeight}, true};
        return;
    }
    const Rect top = {0, 0, gfx::kScreenWidth, kRowHeight};
    const Rect bottom = {0, kBottomY, gfx::kScreenWidth, kRowHeight};
    const Rect bottom_left = {0, kBottomY, kColumnWidth, kRowHeight};
    const Rect bottom_right = {kRightX, kBottomY, kColumnWidth, kRowHeight};
    switch (std::clamp(players, st::kLifeMinPlayers, st::kLifeMaxPlayers)) {
    case 2:
        out[0] = {bottom, false};
        out[1] = {top, true};
        break;
    case 3:
        out[0] = {bottom_left, false};
        out[1] = {bottom_right, false};
        out[2] = {top, true};
        break;
    default:
        out[0] = {bottom_left, false};
        out[1] = {bottom_right, false};
        out[2] = {{kRightX, 0, kColumnWidth, kRowHeight}, true};  // across from player 1's right
        out[3] = {{0, 0, kColumnWidth, kRowHeight}, true};
        break;
    }
}

void LifeScreen::reset(uint32_t)
{
    view_ = game_.active ? View::Game : View::Setup;
    setup_players_ = game_.players;
    setup_start_ = game_.start;
    clear_recent();
}

bool LifeScreen::back()
{
    if (view_ == View::Menu || (view_ == View::Setup && game_.active)) {
        view_ = View::Game;
        return true;
    }
    return false;
}

void LifeScreen::clear_recent()
{
    std::fill(std::begin(recent_), std::end(recent_), 0);
}

RefreshHint LifeScreen::activate(int target, bool held, uint32_t now_ms)
{
    if (view_ == View::Game) {
        const bool minus = target >= kTargetLifeMinus && target < kTargetLifeMinus + st::kLifeMaxPlayers;
        const bool plus = target >= kTargetLifePlus && target < kTargetLifePlus + st::kLifeMaxPlayers;
        if (minus || plus) {
            const int player = target - (minus ? kTargetLifeMinus : kTargetLifePlus);
            const int step = held ? kHeldStep : 1;
            const int made = st::change_life(game_, player, minus ? -step : step);
            if (made == 0) {
                return RefreshHint::None;
            }
            recent_[player] += made;
            recent_at_[player] = now_ms;
            changed_ = true;
            return RefreshHint::Small;
        }
        if (target == kTargetLifeMenu) {
            view_ = View::Menu;
            return RefreshHint::Page;
        }
        return RefreshHint::None;
    }
    if (view_ == View::Menu) {
        switch (target) {
        case kTargetLifeBack:
            view_ = View::Game;
            return RefreshHint::Page;
        case kTargetLifeReset:
            st::reset_life(game_);
            clear_recent();
            changed_ = true;
            view_ = View::Game;
            return RefreshHint::Page;
        case kTargetLifeNew:
            setup_players_ = game_.players;
            setup_start_ = game_.start;
            view_ = View::Setup;
            return RefreshHint::Page;
        case kTargetLifeLeave:
            request_ = Request::Leave;
            return RefreshHint::Page;
        default:
            return RefreshHint::None;
        }
    }
    // The setup.
    if (target >= kTargetLifePlayers && target < kTargetLifePlayers + 3) {
        setup_players_ = st::kLifeMinPlayers + (target - kTargetLifePlayers);
        return RefreshHint::Small;
    }
    if (target >= kTargetLifeStart && target < kTargetLifeStart + 3) {
        setup_start_ = st::kLifeStarts[target - kTargetLifeStart];
        return RefreshHint::Small;
    }
    if (target == kTargetLifeBegin) {
        st::new_life_game(game_, setup_players_, setup_start_);
        clear_recent();
        changed_ = true;
        view_ = View::Game;
        return RefreshHint::Page;
    }
    if (target == kTargetLifeBack) {
        if (game_.active) {
            view_ = View::Game;
        } else {
            request_ = Request::Leave;
        }
        return RefreshHint::Page;
    }
    return RefreshHint::None;
}

uint32_t LifeScreen::ms_until_next_tick(uint32_t now_ms) const
{
    uint32_t wait = std::numeric_limits<uint32_t>::max();
    if (view_ != View::Game) {
        return wait;
    }
    for (int player = 0; player < game_.players; ++player) {
        if (recent_[player] != 0) {
            const int32_t left = static_cast<int32_t>(recent_at_[player] + kRecentMs - now_ms);
            wait = std::min(wait, static_cast<uint32_t>(std::max(left, int32_t{0})));
        }
    }
    return wait;
}

bool LifeScreen::tick(uint32_t now_ms)
{
    bool faded = false;
    for (int player = 0; player < st::kLifeMaxPlayers; ++player) {
        if (recent_[player] != 0 && static_cast<int32_t>(now_ms - (recent_at_[player] + kRecentMs)) >= 0) {
            recent_[player] = 0;
            faded = true;
        }
    }
    return faded && view_ == View::Game;
}

bool LifeScreen::take_changed()
{
    const bool changed = changed_;
    changed_ = false;
    return changed;
}

LifeScreen::Request LifeScreen::take_request()
{
    const Request request = request_;
    request_ = Request::None;
    return request;
}

void LifeScreen::render(Canvas &canvas, HitList &targets, Expression face) const
{
    canvas.clear(Gray::White);
    switch (view_) {
    case View::Setup:
        render_setup(canvas, targets, face);
        break;
    case View::Game:
        render_game(canvas, targets);
        break;
    case View::Menu:
        render_menu(canvas, targets, face);
        break;
    }
}

void LifeScreen::render_setup(Canvas &canvas, HitList &targets, Expression face) const
{
    // Landscape: Pip on the left, the choices on the right. Portrait: Pip
    // above them, everything moved down by dy.
    const bool portrait = is_portrait(canvas);
    const int x = portrait ? 24 : 360;
    const int dy = portrait ? 344 : 0;
    add_button(canvas, targets, kTargetLifeBack, {24, 14, 110, 50}, "Back", false);
    if (portrait) {
        draw_pip(canvas, canvas.width() / 2, 236, face);
        canvas.draw_text(152, 54, "Life counter", fonts::ui_sans_bold_40, Gray::Black);
    } else {
        draw_pip(canvas, 180, 290, face);
        canvas.draw_text(360, 64, "Life counter", fonts::ui_sans_bold_40, Gray::Black);
    }
    char label[8];
    canvas.draw_text(x, 128 + dy, "Players", fonts::ui_sans_bold_22, Gray::Black);
    for (int i = 0; i < 3; ++i) {
        std::snprintf(label, sizeof(label), "%d", st::kLifeMinPlayers + i);
        add_button(canvas, targets, kTargetLifePlayers + i, {x + i * 136, 142 + dy, 120, 56}, label,
                   setup_players_ == st::kLifeMinPlayers + i);
    }
    canvas.draw_text(x, 236 + dy, "Starting life", fonts::ui_sans_bold_22, Gray::Black);
    for (int i = 0; i < 3; ++i) {
        std::snprintf(label, sizeof(label), "%d", st::kLifeStarts[i]);
        add_button(canvas, targets, kTargetLifeStart + i, {x + i * 136, 250 + dy, 120, 56}, label,
                   setup_start_ == st::kLifeStarts[i]);
    }
    add_button(canvas, targets, kTargetLifeBegin, {x, 340 + dy, portrait ? canvas.width() - 2 * x : 392, 64},
               game_.active ? "Start a new game" : "Start", true);
}

void LifeScreen::render_game(Canvas &canvas, HitList &targets) const
{
    // Menu first: where it overlaps a panel, the first target found wins.
    const Rect pill = menu_pill(canvas);
    const bool portrait = is_portrait(canvas);
    targets.add(kTargetLifeMenu, {pill.x - 10, pill.y - 10, pill.w + 20, pill.h + 20});
    Panel panels[st::kLifeMaxPlayers];
    layout(game_.players, panels, portrait);
    for (int player = 0; player < game_.players; ++player) {
        const Panel &panel = panels[player];
        const Rect &r = panel.rect;
        draw_panel(canvas, r, player, game_.life[player], recent_[player]);
        const Rect left = {r.x, r.y, r.w / 2, r.h};
        const Rect right = {r.x + r.w / 2, r.y, r.w - r.w / 2, r.h};
        if (panel.flipped) {
            canvas.rotate_180(r);  // their left is our right
        }
        targets.add(kTargetLifeMinus + player, panel.flipped ? right : left);
        targets.add(kTargetLifePlus + player, panel.flipped ? left : right);
    }
    canvas.fill_rect({0, portrait ? kPortraitRowHeight : kRowHeight, canvas.width(), kDivider}, Gray::Black);
    if (!portrait && game_.players >= 3) {
        canvas.fill_rect({kColumnWidth, kBottomY, kDivider, kRowHeight}, Gray::Black);
    }
    if (!portrait && game_.players == 4) {
        canvas.fill_rect({kColumnWidth, 0, kDivider, kRowHeight}, Gray::Black);
    }
    canvas.fill_round_rect(pill, 24, Gray::White);
    canvas.stroke_round_rect(pill, 24, 3, Gray::Black);
    draw_text_centered(canvas, pill, pill.y + pill.h / 2 + 8, "Menu", fonts::ui_sans_bold_22, Gray::Black);
}

void LifeScreen::render_menu(Canvas &canvas, HitList &targets, Expression face) const
{
    const bool portrait = is_portrait(canvas);
    const int x = portrait ? 24 : 360;
    const int w = portrait ? canvas.width() - 2 * x : 392;
    const int dy = portrait ? 336 : 0;
    if (portrait) {
        draw_pip(canvas, canvas.width() / 2, 190, face);
    } else {
        draw_pip(canvas, 180, 290, face);
    }
    canvas.draw_text(x, 64 + dy, "Life counter", fonts::ui_sans_bold_40, Gray::Black);
    char line[48];
    std::snprintf(line, sizeof(line), "%d players, starting at %d life", game_.players, game_.start);
    canvas.draw_text(x, 104 + dy, line, fonts::ui_sans_20, Gray::Black);
    add_button(canvas, targets, kTargetLifeBack, {x, 130 + dy, w, 60}, "Back to the game", true);
    add_button(canvas, targets, kTargetLifeReset, {x, 206 + dy, w, 60}, "Reset life", false);
    add_button(canvas, targets, kTargetLifeNew, {x, 282 + dy, w, 60}, "New game", false);
    add_button(canvas, targets, kTargetLifeLeave, {x, 358 + dy, w, 60}, "Leave", false);
}

}  // namespace pip::ui
