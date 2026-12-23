#pragma once

#include <cstdint>

#include "pip/gfx/canvas.h"
#include "pip/state/life.h"
#include "pip/ui/hit.h"
#include "pip/ui/pip_art.h"
#include "pip/ui/refresh.h"

namespace pip::ui {

inline constexpr int kTargetLifeMinus = 1000;    // + player, 0-3
inline constexpr int kTargetLifePlus = 1010;     // + player, 0-3
inline constexpr int kTargetLifeMenu = 1020;
inline constexpr int kTargetLifePlayers = 1021;  // + 0-2: 2, 3 or 4 players
inline constexpr int kTargetLifeStart = 1025;    // + 0-2: 20, 30 or 40 life
inline constexpr int kTargetLifeBegin = 1028;
inline constexpr int kTargetLifeBack = 1029;
inline constexpr int kTargetLifeReset = 1030;
inline constexpr int kTargetLifeNew = 1031;
inline constexpr int kTargetLifeLeave = 1032;
inline constexpr int kTargetLifeFirst = kTargetLifeMinus;
inline constexpr int kTargetLifeLast = kTargetLifeLeave;

// The life counter, on the whole screen, for games like Magic: The Gathering.
// One panel per player:
//   2 players face each other (top and bottom halves);
//   3: one across the top, two along the bottom;
//   4: two and two.
// The top row is drawn upside down for the players across the table. A tap
// on a panel's left half takes 1 life, on its right half gives 1; holding
// makes it 10. The running change shows under the total until changes stop
// for kRecentMs. Menu, in the middle: back to the game, reset, a new game,
// or leave.
class LifeScreen {
public:
    enum class Request : uint8_t { None, Leave };

    static constexpr uint32_t kRecentMs = 3000;
    static constexpr int kHeldStep = 10;

    explicit LifeScreen(state::LifeGame &game) : game_(game) {}

    // On opening: the game when one is on, else the setup.
    void reset(uint32_t now_ms);
    // Back one step. False when the shell should leave the tool.
    bool back();
    // `held`: a long touch rather than a tap.
    RefreshHint activate(int target, bool held, uint32_t now_ms);
    void render(gfx::Canvas &canvas, HitList &targets, Expression face) const;
    // The running changes fading: when the next one does, and doing it.
    uint32_t ms_until_next_tick(uint32_t now_ms) const;
    bool tick(uint32_t now_ms);
    bool take_changed();  // the game changed; the caller saves it
    Request take_request();
    bool in_game() const { return view_ == View::Game; }

    struct Panel {
        gfx::Rect rect;
        bool flipped = false;  // drawn upside down, for across the table
    };
    // Where each player sits for a number of players (2-4); out[] gets one
    // panel per player, in turn order clockwise from the bottom left.
    // In portrait (plan §3.16) two players face each other from the short
    // ends; three and four keep the landscape table layout.
    static void layout(int players, Panel *out, bool portrait = false);
    // Whether this view has a portrait layout: everything but a game of three
    // or four, whose table layout is the same however Pip lies.
    bool portrait_ok() const { return view_ != View::Game || game_.players <= 2; }

private:
    enum class View : uint8_t { Setup, Game, Menu };

    void clear_recent();
    void render_setup(gfx::Canvas &canvas, HitList &targets, Expression face) const;
    void render_game(gfx::Canvas &canvas, HitList &targets) const;
    void render_menu(gfx::Canvas &canvas, HitList &targets, Expression face) const;

    state::LifeGame &game_;
    View view_ = View::Setup;
    int setup_players_ = 2;
    int setup_start_ = 20;
    int recent_[state::kLifeMaxPlayers] = {};
    uint32_t recent_at_[state::kLifeMaxPlayers] = {};
    bool changed_ = false;
    Request request_ = Request::None;
};

}  // namespace pip::ui
