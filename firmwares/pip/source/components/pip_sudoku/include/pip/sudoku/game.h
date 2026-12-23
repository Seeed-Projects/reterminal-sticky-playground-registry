#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <string>
#include <vector>

#include "pip/sudoku/sudoku.h"

// One Sudoku being played, and what's kept between puzzles: where each pack
// is up to, and how many were solved. Saved as sudoku.json; the givens come
// from the pack and the solution from the solver, so neither is stored.
namespace pip::sudoku {

struct Game {
    uint32_t seq = 0;   // grows with every save; the newest valid copy wins
    bool active = false;  // a puzzle is on the board
    Level level = Level::Easy;
    int index = 0;      // in its level's pack
    Grid givens{};
    Grid solution{};
    Grid entries{};     // the player's digits; 0 where empty, and always 0 on a given
    std::array<uint16_t, kCells> marks{};  // pencil marks: bit d for digit d
    uint32_t played_s = 0;
    bool solved = false;
    std::array<int, kLevels> next{};  // the next puzzle to start in each pack
    std::array<int, kLevels> wins{};  // puzzles solved, per level
};

// Starts the next puzzle of `level`.
void start(Game &game, Level level);
// Fills in the givens and solution for the saved level and index. False if
// they don't make a puzzle (the game is then cleared).
bool restore(Game &game);

uint8_t digit_at(const Game &game, int cell);  // a given or an entry; 0 when empty
bool is_given(const Game &game, int cell);

// One move's undo record: the cells it changed, as they were before.
struct Change {
    uint8_t cell;
    uint8_t entry;
    uint16_t marks;
};
using Move = std::vector<Change>;

// The edits. Each returns false when nothing changed (a given, the same
// digit). Placing a digit also clears it from the pencil marks of the cells it
// sees.
bool set_digit(Game &game, int cell, int digit, Move &move);
bool toggle_mark(Game &game, int cell, int digit, Move &move);
bool erase(Game &game, int cell, Move &move);  // the digit, or else the marks
void undo(Game &game, const Move &move);

// Cells whose digit appears again in their row, column or box.
std::bitset<kCells> conflicts(const Game &game);
int placed(const Game &game, int digit);  // on the board, givens included
// True once, when the last cell makes the board match the solution: marks the
// game solved and counts the win.
bool take_solved(Game &game);

std::string to_json(const Game &game);
bool from_json(const std::string &json, Game &out);  // restore()s too
// The valid copy with the highest seq (its index in `copies`), or -1.
int load_newest(const std::vector<std::string> &copies, Game &out);

}  // namespace pip::sudoku
