#include "pip/ui/refresh.h"

namespace pip::ui {

const char *panel_mode_name(PanelMode mode)
{
    switch (mode) {
    case PanelMode::MonoPartial:
        return "mono_partial";
    case PanelMode::MonoFull:
        return "mono_full";
    case PanelMode::Gray4:
        return "gray4";
    }
    return "?";
}

PanelMode RefreshPolicy::choose(RefreshHint hint)
{
    if (hint == RefreshHint::Picture) {
        spent_ = 0;
        full_next_ = false;
        return PanelMode::Gray4;
    }
    if (full_next_) {
        full_next_ = false;
        spent_ = 0;
        turns_ = 0;
        return PanelMode::MonoFull;
    }
    if (hint == RefreshHint::Turn) {
        if (++turns_ >= turns_per_full_) {
            turns_ = 0;
            spent_ = 0;
            return PanelMode::MonoFull;
        }
        return PanelMode::MonoPartial;
    }
    spent_ += hint == RefreshHint::Page ? page_cost_ : 1;
    if (spent_ >= hard_cap_) {
        spent_ = 0;
        return PanelMode::MonoFull;
    }
    return PanelMode::MonoPartial;
}

}  // namespace pip::ui
