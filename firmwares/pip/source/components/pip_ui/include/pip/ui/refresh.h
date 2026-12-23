#pragma once

#include <cstdint>

namespace pip::ui {

// How much of the screen changed since the last frame
// (docs/ARCHITECTURE_PLAN.md §3.3). Ordered: a frame takes the largest hint
// of everything merged into it.
enum class RefreshHint : uint8_t {
    None,
    Small,    // a few elements: focus ring, expression, a checkbox
    Turn,     // a book's page turned: all of it changes, but often
    Page,     // a new screen
    Picture,  // gray content: photos, covers, sleep screens
};

enum class PanelMode : uint8_t { MonoPartial, MonoFull, Gray4 };

const char *panel_mode_name(PanelMode mode);

// Chooses the panel refresh for each frame. Partial refreshes are fast but
// leave ghosting, so each one spends from a budget: Small costs 1, Page costs
// page_cost. Frames stay partial while someone is interacting; once the budget
// is spent, the display clears the ghosting with a full refresh as soon as the
// screen has been quiet for a moment (cleanup_due()). Only if partials keep
// coming up to hard_cap is a frame forced to full. The first frame is always
// full; Picture frames are gray4 and reset the budget.
//
// Page turns are different: someone reading doesn't want a flash a moment
// after each page, so they spend nothing from the budget; instead every
// turns_per_full-th turn is itself a full refresh.
class RefreshPolicy {
public:
    explicit RefreshPolicy(int budget = 8, int page_cost = 4, int hard_cap = 16, int turns_per_full = 6)
        : budget_(budget), page_cost_(page_cost), hard_cap_(hard_cap), turns_per_full_(turns_per_full)
    {
    }

    PanelMode choose(RefreshHint hint);

    // True when ghosting should be cleared at the next quiet moment.
    bool cleanup_due() const { return spent_ >= budget_; }
    void cleanup_done() { spent_ = 0; }

    // The next mono frame is a full refresh (e.g. after waking from sleep).
    void force_full() { full_next_ = true; }

    int spent() const { return spent_; }

private:
    int budget_;
    int page_cost_;
    int hard_cap_;
    int turns_per_full_;
    int spent_ = 0;
    int turns_ = 0;
    bool full_next_ = true;
};

}  // namespace pip::ui
