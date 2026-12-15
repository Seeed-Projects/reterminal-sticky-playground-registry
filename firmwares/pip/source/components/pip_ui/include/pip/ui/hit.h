#pragma once

#include <array>

#include "pip/gfx/canvas.h"

namespace pip::ui {

struct Target {
    int id = -1;
    gfx::Rect rect;
};

// Interactive areas recorded while a screen renders, in focus order. Taps are
// hit-tested against exactly what was drawn.
class HitList {
public:
    void clear() { count_ = 0; }
    void add(int id, const gfx::Rect &rect);
    int find(int x, int y) const;  // target id under the point, or -1
    int index_of(int id) const;    // position in focus order, or -1
    int size() const { return count_; }
    const Target &at(int index) const { return items_[index]; }

private:
    // Sudoku's board needs 95 (81 cells, the keypad and its buttons); past
    // the end, targets are dropped.
    std::array<Target, 128> items_{};
    int count_ = 0;
};

}  // namespace pip::ui
