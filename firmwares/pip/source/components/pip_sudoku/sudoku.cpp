#include "pip/sudoku/sudoku.h"

#include <algorithm>

namespace pip::sudoku {
namespace {

constexpr uint16_t kAllDigits = 0x3FE;  // bits 1-9

int bit_count(uint16_t mask)
{
    return __builtin_popcount(mask);
}

int row_of(int cell)
{
    return cell / 9;
}

int col_of(int cell)
{
    return cell % 9;
}

int box_of(int cell)
{
    return (cell / 27) * 3 + (cell % 9) / 3;
}

// The 27 units: rows, then columns, then boxes.
const std::array<std::array<uint8_t, 9>, 27> &units()
{
    static const auto table = [] {
        std::array<std::array<uint8_t, 9>, 27> u{};
        for (int i = 0; i < 9; ++i) {
            for (int j = 0; j < 9; ++j) {
                u[i][j] = static_cast<uint8_t>(i * 9 + j);
                u[9 + i][j] = static_cast<uint8_t>(j * 9 + i);
                u[18 + i][j] = static_cast<uint8_t>((i / 3) * 27 + (i % 3) * 3 + (j / 3) * 9 + j % 3);
            }
        }
        return u;
    }();
    return table;
}

// Digits used in each row, column and box, as bitmasks.
struct Used {
    uint16_t rows[9] = {};
    uint16_t cols[9] = {};
    uint16_t boxes[9] = {};

    uint16_t free_at(int cell) const
    {
        return kAllDigits & ~(rows[row_of(cell)] | cols[col_of(cell)] | boxes[box_of(cell)]);
    }
    void toggle(int cell, int digit)
    {
        const uint16_t bit = static_cast<uint16_t>(1u << digit);
        rows[row_of(cell)] ^= bit;
        cols[col_of(cell)] ^= bit;
        boxes[box_of(cell)] ^= bit;
    }
};

bool load(const Grid &grid, Used &used)
{
    for (int cell = 0; cell < kCells; ++cell) {
        const int digit = grid[cell];
        if (digit == 0) {
            continue;
        }
        if (digit > 9 || (used.free_at(cell) & (1u << digit)) == 0) {
            return false;
        }
        used.toggle(cell, digit);
    }
    return true;
}

// The empty cell with the fewest candidates, or -1 when the grid is full.
int most_constrained(const Grid &grid, const Used &used, uint16_t &candidates)
{
    int best = -1;
    int best_count = 10;
    for (int cell = 0; cell < kCells && best_count > 1; ++cell) {
        if (grid[cell] != 0) {
            continue;
        }
        const uint16_t mask = used.free_at(cell);
        if (bit_count(mask) < best_count) {
            best = cell;
            best_count = bit_count(mask);
            candidates = mask;
        }
    }
    return best;
}

void search(Grid &grid, Used &used, int limit, Grid *first, int &found)
{
    uint16_t candidates = 0;
    const int cell = most_constrained(grid, used, candidates);
    if (cell < 0) {
        if (found == 0 && first != nullptr) {
            *first = grid;
        }
        ++found;
        return;
    }
    for (int digit = 1; digit <= 9 && found < limit; ++digit) {
        if ((candidates & (1u << digit)) == 0) {
            continue;
        }
        grid[cell] = static_cast<uint8_t>(digit);
        used.toggle(cell, digit);
        search(grid, used, limit, first, found);
        used.toggle(cell, digit);
        grid[cell] = 0;
    }
}

bool fill(Grid &grid, Used &used, std::mt19937 &rng)
{
    uint16_t candidates = 0;
    const int cell = most_constrained(grid, used, candidates);
    if (cell < 0) {
        return true;
    }
    std::array<int, 9> digits = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    std::shuffle(digits.begin(), digits.end(), rng);
    for (int digit : digits) {
        if ((candidates & (1u << digit)) == 0) {
            continue;
        }
        grid[cell] = static_cast<uint8_t>(digit);
        used.toggle(cell, digit);
        if (fill(grid, used, rng)) {
            return true;
        }
        used.toggle(cell, digit);
        grid[cell] = 0;
    }
    return false;
}

// --- The grader: candidates, solved the way a person does --------------------

struct Logic {
    Grid grid;
    std::array<uint16_t, kCells> candidates;

    void place(int cell, int digit)
    {
        grid[cell] = static_cast<uint8_t>(digit);
        candidates[cell] = 0;
        for (uint8_t peer : peers(cell)) {
            candidates[peer] &= static_cast<uint16_t>(~(1u << digit));
        }
    }

    bool naked_single()
    {
        for (int cell = 0; cell < kCells; ++cell) {
            if (grid[cell] == 0 && bit_count(candidates[cell]) == 1) {
                place(cell, __builtin_ctz(candidates[cell]));
                return true;
            }
        }
        return false;
    }

    bool hidden_single()
    {
        for (const auto &unit : units()) {
            for (int digit = 1; digit <= 9; ++digit) {
                int only = -1;
                int count = 0;
                for (uint8_t cell : unit) {
                    if (candidates[cell] & (1u << digit)) {
                        only = cell;
                        ++count;
                    }
                }
                if (count == 1) {
                    place(only, digit);
                    return true;
                }
            }
        }
        return false;
    }

    // Removes `digit` from the cells of `unit` that `keep` says to leave alone.
    template <typename Keep>
    bool eliminate(const std::array<uint8_t, 9> &unit, int digit, Keep keep)
    {
        bool changed = false;
        for (uint8_t cell : unit) {
            if (!keep(cell) && (candidates[cell] & (1u << digit))) {
                candidates[cell] &= static_cast<uint16_t>(~(1u << digit));
                changed = true;
            }
        }
        return changed;
    }

    // Pointing (a box's candidates for a digit lie in one row or column) and
    // claiming (a row's or column's lie in one box).
    bool locked_candidates()
    {
        const auto &u = units();
        for (int index = 0; index < 27; ++index) {
            for (int digit = 1; digit <= 9; ++digit) {
                int rows = 0;
                int cols = 0;
                int boxes = 0;
                for (uint8_t cell : u[index]) {
                    if (candidates[cell] & (1u << digit)) {
                        rows |= 1 << row_of(cell);
                        cols |= 1 << col_of(cell);
                        boxes |= 1 << box_of(cell);
                    }
                }
                if (rows == 0) {
                    continue;
                }
                const int box = index - 18;
                const auto in_box = [&](uint8_t cell) { return box_of(cell) == box; };
                if (index >= 18 && bit_count(rows) == 1 && eliminate(u[__builtin_ctz(rows)], digit, in_box)) {
                    return true;
                }
                if (index >= 18 && bit_count(cols) == 1 && eliminate(u[9 + __builtin_ctz(cols)], digit, in_box)) {
                    return true;
                }
                if (index < 18 && bit_count(boxes) == 1) {
                    const auto in_line = [&](uint8_t cell) {
                        return index < 9 ? row_of(cell) == index : col_of(cell) == index - 9;
                    };
                    if (eliminate(u[18 + __builtin_ctz(boxes)], digit, in_line)) {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    bool naked_pair()
    {
        for (const auto &unit : units()) {
            for (int i = 0; i < 9; ++i) {
                const uint16_t pair = candidates[unit[i]];
                if (bit_count(pair) != 2) {
                    continue;
                }
                for (int j = i + 1; j < 9; ++j) {
                    if (candidates[unit[j]] != pair) {
                        continue;
                    }
                    bool changed = false;
                    for (int k = 0; k < 9; ++k) {
                        if (k != i && k != j && (candidates[unit[k]] & pair)) {
                            candidates[unit[k]] &= static_cast<uint16_t>(~pair);
                            changed = true;
                        }
                    }
                    if (changed) {
                        return true;
                    }
                }
            }
        }
        return false;
    }
};

}  // namespace

const char *level_name(Level level)
{
    switch (level) {
    case Level::Easy:
        return "Easy";
    case Level::Medium:
        return "Medium";
    case Level::Hard:
        return "Hard";
    }
    return "?";
}

const std::array<uint8_t, 20> &peers(int cell)
{
    static const auto table = [] {
        std::array<std::array<uint8_t, 20>, kCells> t{};
        for (int c = 0; c < kCells; ++c) {
            int n = 0;
            for (int other = 0; other < kCells; ++other) {
                if (other != c && (row_of(other) == row_of(c) || col_of(other) == col_of(c) ||
                                   box_of(other) == box_of(c))) {
                    t[c][n++] = static_cast<uint8_t>(other);
                }
            }
        }
        return t;
    }();
    return table[cell];
}

bool consistent(const Grid &grid)
{
    Used used;
    return load(grid, used);
}

int count_solutions(const Grid &puzzle, int limit, Grid *first)
{
    Used used;
    if (!load(puzzle, used)) {
        return 0;
    }
    Grid grid = puzzle;
    int found = 0;
    search(grid, used, limit, first, found);
    return found;
}

Technique grade(const Grid &puzzle)
{
    Used used;
    if (!load(puzzle, used)) {
        return Technique::Unsolved;
    }
    Logic logic;
    logic.grid = puzzle;
    for (int cell = 0; cell < kCells; ++cell) {
        logic.candidates[cell] = puzzle[cell] == 0 ? used.free_at(cell) : 0;
    }
    Technique hardest = Technique::NakedSingle;
    while (std::count(logic.grid.begin(), logic.grid.end(), 0) > 0) {
        for (int cell = 0; cell < kCells; ++cell) {
            if (logic.grid[cell] == 0 && logic.candidates[cell] == 0) {
                return Technique::Unsolved;  // a contradiction
            }
        }
        if (logic.naked_single()) {
            continue;
        }
        if (logic.hidden_single()) {
            hardest = std::max(hardest, Technique::HiddenSingle);
        } else if (logic.locked_candidates()) {
            hardest = std::max(hardest, Technique::LockedCandidates);
        } else if (logic.naked_pair()) {
            hardest = std::max(hardest, Technique::NakedPair);
        } else {
            return Technique::Unsolved;
        }
    }
    return consistent(logic.grid) ? hardest : Technique::Unsolved;
}

int givens(const Grid &grid)
{
    return kCells - static_cast<int>(std::count(grid.begin(), grid.end(), 0));
}

bool fits_level(const Grid &puzzle, Level level)
{
    if (count_solutions(puzzle, 2) != 1) {
        return false;
    }
    const Technique technique = grade(puzzle);
    switch (level) {
    case Level::Easy:
        return technique <= Technique::HiddenSingle && givens(puzzle) >= 36;
    case Level::Medium:
        return technique == Technique::HiddenSingle && givens(puzzle) <= 32;
    case Level::Hard:
        return technique == Technique::LockedCandidates || technique == Technique::NakedPair;
    }
    return false;
}

Grid random_solution(std::mt19937 &rng)
{
    Grid grid{};
    Used used;
    fill(grid, used, rng);
    return grid;
}

Grid make_puzzle(const Grid &solution, int target_givens, std::mt19937 &rng)
{
    Grid puzzle = solution;
    std::array<int, 41> pairs{};  // cell i with 80 - i; 40 is the centre on its own
    for (int i = 0; i < 41; ++i) {
        pairs[i] = i;
    }
    std::shuffle(pairs.begin(), pairs.end(), rng);
    for (int cell : pairs) {
        if (target_givens > 0 && givens(puzzle) <= target_givens) {
            break;
        }
        const uint8_t a = puzzle[cell];
        const uint8_t b = puzzle[80 - cell];
        puzzle[cell] = 0;
        puzzle[80 - cell] = 0;
        if (count_solutions(puzzle, 2) != 1) {
            puzzle[cell] = a;
            puzzle[80 - cell] = b;
        }
    }
    return puzzle;
}

std::string to_text(const Grid &grid)
{
    std::string text(kCells, '.');
    for (int cell = 0; cell < kCells; ++cell) {
        if (grid[cell] >= 1 && grid[cell] <= 9) {
            text[cell] = static_cast<char>('0' + grid[cell]);
        }
    }
    return text;
}

bool from_text(const std::string &text, Grid &out)
{
    if (text.size() != kCells) {
        return false;
    }
    Grid grid{};
    for (int cell = 0; cell < kCells; ++cell) {
        const char c = text[cell];
        if (c >= '1' && c <= '9') {
            grid[cell] = static_cast<uint8_t>(c - '0');
        } else if (c != '.' && c != '0') {
            return false;
        }
    }
    out = grid;
    return true;
}

}  // namespace pip::sudoku
