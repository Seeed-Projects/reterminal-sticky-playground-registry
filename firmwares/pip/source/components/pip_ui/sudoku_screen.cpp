#include "pip/ui/sudoku_screen.h"

#include <algorithm>
#include <cstdio>

#include "pip/gfx/fonts.h"
#include "pip/ui/chrome.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;
namespace sd = sudoku;

constexpr uint32_t kGapCapMs = 2 * 60 * 1000;  // a longer pause counts as two minutes
constexpr size_t kMaxMoves = 200;
constexpr int kCell = SudokuScreen::kCellSize;
constexpr int kPanelX = 488;
constexpr int kPanelW = 298;
constexpr int kKeyW = 94;
constexpr int kKeyH = 74;
constexpr int kKeyGap = 8;
constexpr int kKeyTop = 78;

// Portrait (plan §3.16): the header with Back and New puzzle, the board
// across the width, then the keypad with Pencil, Erase and Undo beside it.
constexpr int kPortraitGridY = 100;
constexpr int kPortraitKeysTop = 562;
constexpr int kPortraitKeyW = 92;
constexpr int kPortraitKeyH = 60;
constexpr int kPortraitToolX = 317;
constexpr int kPortraitToolW = 148;

// Where everything goes on this canvas.
struct Layout {
    explicit Layout(const Canvas &canvas)
        : portrait(is_portrait(canvas)), grid_y(portrait ? kPortraitGridY : SudokuScreen::kGridY)
    {
    }

    Rect cell(int cell) const
    {
        return {SudokuScreen::kGridX + (cell % 9) * kCell, grid_y + (cell / 9) * kCell, kCell, kCell};
    }
    Rect key(int digit) const
    {
        const int i = digit - 1;
        if (portrait) {
            return {SudokuScreen::kGridX + (i % 3) * (kPortraitKeyW + kKeyGap),
                    kPortraitKeysTop + (i / 3) * (kPortraitKeyH + kKeyGap), kPortraitKeyW, kPortraitKeyH};
        }
        return {kPanelX + (i % 3) * (kKeyW + kKeyGap), kKeyTop + (i / 3) * (kKeyH + kKeyGap), kKeyW, kKeyH};
    }
    // Pencil, Erase and Undo: a row under the keys (landscape), or a column
    // beside them (portrait).
    Rect tool(int slot) const
    {
        if (portrait) {
            return {kPortraitToolX, kPortraitKeysTop + slot * (kPortraitKeyH + kKeyGap), kPortraitToolW, kPortraitKeyH};
        }
        return {kPanelX + slot * (kKeyW + kKeyGap), kKeyTop + 3 * (kKeyH + kKeyGap) + 4, kKeyW, 56};
    }
    int grid_bottom() const { return grid_y + 9 * kCell; }

    bool portrait;
    int grid_y;
};

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, box);
}

void draw_digit(Canvas &canvas, const Rect &box, int baseline, int digit, const gfx::Font &font, Gray ink)
{
    const char text[2] = {static_cast<char>('0' + digit), '\0'};
    draw_text_centered(canvas, box, baseline, text, font, ink);
}

}  // namespace

void SudokuScreen::reset(uint32_t now_ms)
{
    view_ = game_.active && !game_.solved ? View::Board : View::Levels;
    selected_ = -1;
    confirm_new_ = false;
    timing_ = true;
    last_ms_ = now_ms;
    carry_ms_ = 0;
}

bool SudokuScreen::back()
{
    if (confirm_new_) {
        confirm_new_ = false;
        return true;
    }
    return false;  // the game is saved as it is: leave the tool
}

void SudokuScreen::count_time(uint32_t now_ms)
{
    if (timing_ && view_ == View::Board && game_.active && !game_.solved) {
        carry_ms_ += std::min<uint32_t>(now_ms - last_ms_, kGapCapMs);
        game_.played_s += carry_ms_ / 1000;
        carry_ms_ %= 1000;
    }
    timing_ = true;
    last_ms_ = now_ms;
}

void SudokuScreen::place(int digit)
{
    if (selected_ < 0 || game_.solved) {
        return;
    }
    sd::Move move;
    bool done = false;
    if (pencil_) {
        done = sd::toggle_mark(game_, selected_, digit, move);
    } else if (game_.entries[selected_] == digit) {
        done = sd::erase(game_, selected_, move);  // the same digit again takes it back out
    } else {
        done = sd::set_digit(game_, selected_, digit, move);
    }
    if (!done) {
        return;
    }
    moves_.push_back(std::move(move));
    if (moves_.size() > kMaxMoves) {
        moves_.erase(moves_.begin());
    }
    changed_ = true;
    if (sd::take_solved(game_)) {
        selected_ = -1;
        request_ = Request::Solved;
    }
}

RefreshHint SudokuScreen::activate(int target, uint32_t now_ms)
{
    count_time(now_ms);
    if (target == kTargetSudokuLeave) {
        request_ = Request::Leave;
        return RefreshHint::Page;
    }
    if (view_ == View::Levels) {
        if (target >= kTargetSudokuLevel && target < kTargetSudokuLevel + sd::kLevels) {
            sd::start(game_, static_cast<sd::Level>(target - kTargetSudokuLevel));
            moves_.clear();
            selected_ = -1;
            pencil_ = false;
            view_ = View::Board;
            changed_ = true;
            return RefreshHint::Page;
        }
        if (target == kTargetSudokuContinue && game_.active && !game_.solved) {
            view_ = View::Board;
            return RefreshHint::Page;
        }
        return RefreshHint::None;
    }
    if (confirm_new_) {
        if (target == kTargetSudokuNewYes || target == kTargetSudokuNewNo) {
            confirm_new_ = false;
            if (target == kTargetSudokuNewYes) {
                view_ = View::Levels;
                return RefreshHint::Page;
            }
            return RefreshHint::Small;
        }
        return RefreshHint::None;
    }
    if (target >= kTargetSudokuCell && target < kTargetSudokuCell + sd::kCells) {
        selected_ = target - kTargetSudokuCell;
        return RefreshHint::Small;
    }
    if (target > kTargetSudokuDigit && target <= kTargetSudokuDigit + 9) {
        place(target - kTargetSudokuDigit);
        return RefreshHint::Small;
    }
    sd::Move move;
    switch (target) {
    case kTargetSudokuPencil:
        pencil_ = !pencil_;
        return RefreshHint::Small;
    case kTargetSudokuErase:
        if (selected_ >= 0 && sd::erase(game_, selected_, move)) {
            moves_.push_back(std::move(move));
            changed_ = true;
        }
        return RefreshHint::Small;
    case kTargetSudokuUndo:
        if (!moves_.empty() && !game_.solved) {
            sd::undo(game_, moves_.back());
            moves_.pop_back();
            changed_ = true;
        }
        return RefreshHint::Small;
    case kTargetSudokuNew:
        if (game_.active && !game_.solved) {
            confirm_new_ = true;
            return RefreshHint::Small;
        }
        view_ = View::Levels;
        return RefreshHint::Page;
    default:
        return RefreshHint::None;
    }
}

bool SudokuScreen::take_changed()
{
    const bool changed = changed_;
    changed_ = false;
    return changed;
}

SudokuScreen::Request SudokuScreen::take_request()
{
    const Request request = request_;
    request_ = Request::None;
    return request;
}

void SudokuScreen::render(Canvas &canvas, HitList &targets, Expression face, const char *line)
{
    if (view_ == View::Levels) {
        render_levels(canvas, targets, face);
        return;
    }
    render_board(canvas, targets);
    if (is_portrait(canvas)) {
        render_portrait_panel(canvas, targets, line);
    } else {
        render_panel(canvas, targets, face, line);
    }
}

void SudokuScreen::render_levels(Canvas &canvas, HitList &targets, Expression face)
{
    // Landscape: Pip on the left, the levels on the right. Portrait: Pip
    // above them.
    const bool portrait = is_portrait(canvas);
    add_button(canvas, targets, kTargetSudokuLeave, {24, 14, 110, 50}, "Back", false);
    const int x = portrait ? 40 : 360;
    if (portrait) {
        draw_pip(canvas, canvas.width() / 2, 250, face);
        canvas.draw_text(152, 54, "Sudoku", fonts::ui_sans_bold_40, Gray::Black);
    } else {
        draw_pip(canvas, 180, 290, face);
        canvas.draw_text(360, 64, "Sudoku", fonts::ui_sans_bold_40, Gray::Black);
    }
    int y = portrait ? 420 : 92;
    char label[48];
    if (game_.active && !game_.solved) {
        std::snprintf(label, sizeof(label), "Continue: %s No. %d", sd::level_name(game_.level), game_.index + 1);
        add_button(canvas, targets, kTargetSudokuContinue, {x, y, 400, 62}, label, true);
        y += 82;
    }
    for (int l = 0; l < sd::kLevels; ++l) {
        add_button(canvas, targets, kTargetSudokuLevel + l, {x, y, 400, 62}, sd::level_name(static_cast<sd::Level>(l)),
                   false);
        y += 74;
    }
    std::snprintf(label, sizeof(label), "Solved: %d easy, %d medium, %d hard", game_.wins[0], game_.wins[1],
                  game_.wins[2]);
    canvas.draw_text(x, y + 22, label, fonts::ui_sans_20, Gray::Black);
}

// Portrait: a header over the board, the keypad and tools under it; asking
// before a new puzzle, or the win, takes the keypad's place.
void SudokuScreen::render_portrait_panel(Canvas &canvas, HitList &targets, const char *line)
{
    const Layout at(canvas);
    const int side = kGridX;
    const int width = canvas.width() - 2 * side;
    char text[80];
    std::snprintf(text, sizeof(text), "%s No. %d \xC2\xB7 %u min%s", sd::level_name(game_.level), game_.index + 1,
                  static_cast<unsigned>(game_.played_s / 60), pencil_ ? ", pencil on" : "");
    canvas.draw_text(side, 88, fit_text(text, fonts::ui_sans_20, width).c_str(), fonts::ui_sans_20, Gray::Black);
    const int below = at.grid_bottom() + 14;
    const int half = (width - 16) / 2;
    if (game_.solved) {
        const Rect area = {0, below, canvas.width(), 0};
        draw_text_centered(canvas, area, below + 52, "Solved!", fonts::ui_sans_bold_40, Gray::Black);
        const unsigned minutes = (game_.played_s + 30) / 60;
        std::snprintf(text, sizeof(text), "%s No. %d in %u minute%s", sd::level_name(game_.level), game_.index + 1,
                      minutes, minutes == 1 ? "" : "s");
        draw_text_centered(canvas, area, below + 86, text, fonts::ui_sans_20, Gray::Black);
        if (line[0] != '\0') {
            draw_text_centered(canvas, area, below + 114, fit_text(line, fonts::ui_sans_20, width).c_str(),
                               fonts::ui_sans_20, Gray::Black);
        }
        add_button(canvas, targets, kTargetSudokuNew, {side, below + 136, half, 60}, "New puzzle", true);
        add_button(canvas, targets, kTargetSudokuLeave, {side + half + 16, below + 136, half, 60}, "Back", false);
        return;
    }
    if (confirm_new_) {
        canvas.draw_wrapped(side, below + 40, width, 2, "Start a new puzzle? This one won't be kept.",
                            fonts::ui_sans_26, Gray::Black);
        add_button(canvas, targets, kTargetSudokuNewYes, {side, below + 120, half, 60}, "New puzzle", true);
        add_button(canvas, targets, kTargetSudokuNewNo, {side + half + 16, below + 120, half, 60}, "Keep playing",
                   false);
        return;
    }
    add_button(canvas, targets, kTargetSudokuLeave, {side, 12, 100, 50}, "Back", false);
    add_button(canvas, targets, kTargetSudokuNew, {canvas.width() - side - 160, 12, 160, 50}, "New puzzle", false);
    for (int digit = 1; digit <= 9; ++digit) {
        const Rect key = at.key(digit);
        const bool all_placed = sd::placed(game_, digit) >= 9;
        canvas.stroke_round_rect(key, 14, all_placed ? 1 : 3, Gray::Black);
        draw_digit(canvas, key, key.y + 45, digit, pencil_ ? fonts::ui_digits_40 : fonts::ui_sans_bold_40,
                   Gray::Black);
        targets.add(kTargetSudokuDigit + digit, key);
    }
    add_button(canvas, targets, kTargetSudokuPencil, at.tool(0), "Pencil", pencil_);
    add_button(canvas, targets, kTargetSudokuErase, at.tool(1), "Erase", false);
    add_button(canvas, targets, kTargetSudokuUndo, at.tool(2), "Undo", false);
}

void SudokuScreen::render_board(Canvas &canvas, HitList &targets)
{
    const Layout at(canvas);
    const auto clash = sd::conflicts(game_);
    const uint8_t chosen = selected_ >= 0 ? sd::digit_at(game_, selected_) : 0;
    for (int cell = 0; cell < sd::kCells; ++cell) {
        const Rect box = at.cell(cell);
        const bool selected = cell == selected_;
        const Gray ink = selected ? Gray::White : Gray::Black;
        if (selected) {
            canvas.fill_rect(box, Gray::Black);
        }
        const uint8_t digit = sd::digit_at(game_, cell);
        if (digit != 0) {
            if (!selected && digit == chosen) {
                canvas.stroke_rect(box.inset(4), 2, Gray::Black);  // the same digit as the selected cell
            }
            draw_digit(canvas, box, box.y + 40, digit,
                       sd::is_given(game_, cell) ? fonts::ui_sans_bold_40 : fonts::ui_digits_40, ink);
        } else {
            for (int d = 1; d <= 9; ++d) {
                if (game_.marks[cell] & (1u << d)) {
                    const Rect sub = {box.x + 1 + (d - 1) % 3 * 16, box.y + 1 + (d - 1) / 3 * 16, 16, 16};
                    draw_digit(canvas, sub, sub.y + 14, d, fonts::ui_digits_16, ink);
                }
            }
        }
        if (clash.test(cell)) {
            for (int k = 0; k < 9; ++k) {  // a corner flag: this digit repeats in its row, column or box
                canvas.fill_rect({box.x + 3, box.y + 3 + k, 9 - k, 1}, ink);
            }
        }
        targets.add(kTargetSudokuCell + cell, box);
    }
    const int span = 9 * kCell;
    for (int i = 0; i <= 9; ++i) {
        const int x = kGridX + i * kCell;
        const int y = at.grid_y + i * kCell;
        const int thick = i % 3 == 0 ? 3 : 1;
        canvas.fill_rect({x - thick / 2, at.grid_y - 1, thick, span + 3}, Gray::Black);
        canvas.fill_rect({kGridX - 1, y - thick / 2, span + 3, thick}, Gray::Black);
    }
}

void SudokuScreen::render_panel(Canvas &canvas, HitList &targets, Expression face, const char *line)
{
    const Layout at(canvas);
    const Rect panel = {kPanelX, 0, kPanelW, canvas.height()};
    char text[64];
    if (game_.solved) {
        draw_pip(canvas, kPanelX + kPanelW / 2, 180, face);
        draw_text_centered(canvas, panel, 326, "Solved!", fonts::ui_sans_bold_40, Gray::Black);
        const unsigned minutes = (game_.played_s + 30) / 60;
        std::snprintf(text, sizeof(text), "%s No. %d in %u minute%s", sd::level_name(game_.level), game_.index + 1,
                      minutes, minutes == 1 ? "" : "s");
        draw_text_centered(canvas, panel, 358, text, fonts::ui_sans_20, Gray::Black);
        if (line[0] != '\0') {
            draw_text_centered(canvas, panel, 386, fit_text(line, fonts::ui_sans_20, kPanelW).c_str(), fonts::ui_sans_20,
                               Gray::Black);
        }
        add_button(canvas, targets, kTargetSudokuNew, {kPanelX, 408, 196, 56}, "New puzzle", true);
        add_button(canvas, targets, kTargetSudokuLeave, {kPanelX + 204, 408, kKeyW, 56}, "Back", false);
        return;
    }
    if (confirm_new_) {
        canvas.draw_wrapped(kPanelX, 120, kPanelW, 3, "Start a new puzzle? This one won't be kept.",
                            fonts::ui_sans_26, Gray::Black);
        add_button(canvas, targets, kTargetSudokuNewYes, {kPanelX, 220, kPanelW, 60}, "New puzzle", true);
        add_button(canvas, targets, kTargetSudokuNewNo, {kPanelX, 296, kPanelW, 60}, "Keep playing", false);
        return;
    }

    std::snprintf(text, sizeof(text), "%s No. %d", sd::level_name(game_.level), game_.index + 1);
    canvas.draw_text(kPanelX, 40, text, fonts::ui_sans_bold_22, Gray::Black);
    std::snprintf(text, sizeof(text), "%u min so far%s", static_cast<unsigned>(game_.played_s / 60),
                  pencil_ ? ", pencil on" : "");
    canvas.draw_text(kPanelX, 66, text, fonts::ui_sans_20, Gray::Black);
    for (int digit = 1; digit <= 9; ++digit) {
        const Rect key = at.key(digit);
        const bool all_placed = sd::placed(game_, digit) >= 9;
        canvas.stroke_round_rect(key, 14, all_placed ? 1 : 3, Gray::Black);
        draw_digit(canvas, key, key.y + 52, digit, pencil_ ? fonts::ui_digits_40 : fonts::ui_sans_bold_40,
                   Gray::Black);
        targets.add(kTargetSudokuDigit + digit, key);
    }
    add_button(canvas, targets, kTargetSudokuPencil, at.tool(0), "Pencil", pencil_);
    add_button(canvas, targets, kTargetSudokuErase, at.tool(1), "Erase", false);
    add_button(canvas, targets, kTargetSudokuUndo, at.tool(2), "Undo", false);
    const Rect below = at.tool(0);
    add_button(canvas, targets, kTargetSudokuNew, {kPanelX, below.bottom() + 12, 196, 56}, "New puzzle", false);
    add_button(canvas, targets, kTargetSudokuLeave, {kPanelX + 204, below.bottom() + 12, kKeyW, 56}, "Back", false);
}

}  // namespace pip::ui
