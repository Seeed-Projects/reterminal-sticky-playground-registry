#pragma once

#include <cstdint>
#include <vector>

#include "pip/gfx/canvas.h"
#include "pip/sudoku/game.h"
#include "pip/ui/hit.h"
#include "pip/ui/pip_art.h"
#include "pip/ui/refresh.h"

namespace pip::ui {

inline constexpr int kTargetSudokuCell = 700;   // + cell, 0-80
inline constexpr int kTargetSudokuDigit = 790;  // + digit, 1-9
inline constexpr int kTargetSudokuPencil = 800;
inline constexpr int kTargetSudokuErase = 801;
inline constexpr int kTargetSudokuUndo = 802;
inline constexpr int kTargetSudokuNew = 803;    // asks first while a puzzle is unsolved
inline constexpr int kTargetSudokuLeave = 804;
inline constexpr int kTargetSudokuLevel = 810;  // + level, 0-2
inline constexpr int kTargetSudokuContinue = 813;
inline constexpr int kTargetSudokuNewYes = 814;
inline constexpr int kTargetSudokuNewNo = 815;

// The Sudoku tool (plan §4.6), on the whole screen: the 450 px grid needs
// more height than the space between the status strip and the tab bar. A
// level picker, then the board with a keypad, pencil marks, erase and undo.
// Play time counts the gaps between taps, each at most two minutes.
class SudokuScreen {
public:
    enum class Request : uint8_t { None, Leave, Solved };

    static constexpr int kCellSize = 50;
    static constexpr int kGridX = 15;
    static constexpr int kGridY = 15;

    explicit SudokuScreen(sudoku::Game &game) : game_(game) {}

    // On opening: the board when a puzzle is on, else the levels.
    void reset(uint32_t now_ms);
    // Back one step. False when the shell should leave the tool.
    bool back();
    RefreshHint activate(int target, uint32_t now_ms);
    void render(gfx::Canvas &canvas, HitList &targets, Expression face, const char *line);
    bool take_changed();  // the game changed; the caller saves it
    Request take_request();
    const sudoku::Game &game() const { return game_; }

private:
    enum class View : uint8_t { Levels, Board };

    void count_time(uint32_t now_ms);
    void place(int digit);
    void render_levels(gfx::Canvas &canvas, HitList &targets, Expression face);
    void render_board(gfx::Canvas &canvas, HitList &targets);
    void render_panel(gfx::Canvas &canvas, HitList &targets, Expression face, const char *line);
    void render_portrait_panel(gfx::Canvas &canvas, HitList &targets, const char *line);

    sudoku::Game &game_;
    View view_ = View::Levels;
    int selected_ = -1;
    bool pencil_ = false;
    bool confirm_new_ = false;
    std::vector<sudoku::Move> moves_;  // for undo, this session only
    bool timing_ = false;
    uint32_t last_ms_ = 0;
    uint32_t carry_ms_ = 0;
    bool changed_ = false;
    Request request_ = Request::None;
};

}  // namespace pip::ui
