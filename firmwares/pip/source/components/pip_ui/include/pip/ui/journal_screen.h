#pragma once

#include <cstdint>
#include <vector>

#include "pip/gfx/canvas.h"
#include "pip/state/journal.h"
#include "pip/state/pet_state.h"
#include "pip/state/zone.h"
#include "pip/ui/hit.h"

namespace pip::ui {

inline constexpr int kTargetJournalUp = 980;
inline constexpr int kTargetJournalDown = 981;
inline constexpr int kJournalRowsPerPage = 6;  // in landscape; portrait fits more (journal_rows_for())

struct JournalView {
    const state::PetState *pet = nullptr;
    const state::Journal *journal = nullptr;  // nullptr: none kept
    int sudoku_solved = 0;
    int voice_waiting = 0;
    state::Zone zone;
    bool twelve_hour = false;
    int64_t now = 0;  // 0 when the clock is unknown
    int page = 0;
    int rows_per_page = kJournalRowsPerPage;  // journal_rows_for() the canvas it goes on
};

// How many timeline lines a page holds on this canvas.
int journal_rows_for(const gfx::Canvas &canvas);

// One line of the timeline: a day's heading, or an event with its time.
struct JournalRow {
    bool heading = false;
    char time[16] = "";
    char text[96] = "";
};

// The timeline's lines, newest first: voice notes waiting, then each day's
// heading ("Today", "Yesterday", "Wed, Nov 5") and its events; events with no
// known time last.
std::vector<JournalRow> journal_rows(const JournalView &view);
int journal_pages(const JournalView &view);
// "Focused for 25 minutes.", "Solved a Medium Sudoku in 12 minutes.", ...
void describe_event(const state::Event &event, char *out, size_t size);
// Journal v1 (plan §3.10): a summary of Pip's time together, then the timeline.
void draw_journal_content(gfx::Canvas &canvas, const JournalView &view, HitList &targets);

}  // namespace pip::ui
