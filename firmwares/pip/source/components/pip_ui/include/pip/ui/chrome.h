#pragma once

#include <cstdint>
#include <string>

#include "pip/gfx/canvas.h"
#include "pip/gfx/font.h"
#include "pip/ui/hit.h"

// Shared screen furniture: status strip, tab bar, buttons and focus ring.
namespace pip::ui {

// Three tabs (plan §3.10, the user's change of 2026-11-12): the Journal is a
// tile in the Tools grid.
enum class Tab : uint8_t { Companion, Tools, Settings };
inline constexpr int kTabCount = 3;

inline constexpr int kStatusHeight = 52;
// The landscape layout's tab bar and content area. Screens that also lay out
// in portrait (plan §3.16) use tab_top() and content_area() instead.
inline constexpr int kTabTop = 404;
inline constexpr gfx::Rect kContentArea = {0, kStatusHeight, gfx::kScreenWidth, kTabTop - kStatusHeight};
inline constexpr int kTabBarHeight = gfx::kScreenHeight - kTabTop;

inline bool is_portrait(const gfx::Canvas &canvas)
{
    return canvas.height() > canvas.width();
}
inline int tab_top(const gfx::Canvas &canvas)
{
    return canvas.height() - kTabBarHeight;
}
inline gfx::Rect content_area(const gfx::Canvas &canvas)
{
    return {0, kStatusHeight, canvas.width(), tab_top(canvas) - kStatusHeight};
}

// Tab bar targets use ids kTargetTabBase + tab index.
inline constexpr int kTargetTabBase = 100;
// The status strip's title doubles as a back button inside tools.
inline constexpr int kTargetBack = 90;
// The status strip's job pill, when it opens something (the phone page's
// opens Settings' Phone page, to see its PIN or stop it).
inline constexpr int kTargetStatusPill = 91;

const char *tab_label(Tab tab);

// The phone page (pip_net's LAN portal) as a screen shows it.
struct PortalView {
    bool open = false;      // the page is being served
    bool joining = false;   // asked for, still joining Wi-Fi
    const char *address = "";  // "192.168.1.23"
    const char *pin = "";
    const char *line = "";  // the last outcome, e.g. why it closed
};

struct StatusModel {
    const char *title = "Pip";
    bool title_is_back = false;  // register the title as kTargetBack
    const char *job = nullptr;   // background job pill, e.g. "Focus 24m"
    bool job_is_target = false;  // register the pill as kTargetStatusPill
    int battery_percent = -1;    // -1 when unknown
};

void draw_status(gfx::Canvas &canvas, const StatusModel &status, HitList &targets);
void draw_tabs(gfx::Canvas &canvas, Tab selected, HitList &targets);
// The pill drawn inside a tab's cell (its target), for the focus ring.
gfx::Rect tab_pill(const gfx::Canvas &canvas, const gfx::Rect &cell);
void draw_button(gfx::Canvas &canvas, const gfx::Rect &box, const char *label, bool filled);
void draw_focus_ring(gfx::Canvas &canvas, const gfx::Rect &target);
void draw_text_centered(gfx::Canvas &canvas, const gfx::Rect &box, int baseline, const char *text,
                        const gfx::Font &font, gfx::Gray color);
// The text, cut with "…" at a character boundary to fit max_width.
std::string fit_text(const std::string &text, const gfx::Font &font, int max_width);

}  // namespace pip::ui
