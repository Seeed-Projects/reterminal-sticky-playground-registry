#include "pip/ui/chrome.h"

#include <algorithm>
#include <cstdio>

#include "pip/gfx/fonts.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;

constexpr int kRule = 2;

// Returns the left edge of what it drew.
int draw_battery(Canvas &canvas, int right, int baseline, int percent)
{
    char label[16] = "--%";
    if (percent >= 0) {
        std::snprintf(label, sizeof(label), "%d%%", percent);
    }
    const int text_x = right - gfx::text_width(fonts::ui_sans_20, label);
    canvas.draw_text(text_x, baseline, label, fonts::ui_sans_20, Gray::Black);

    const Rect shell = {text_x - 52, baseline - 17, 38, 18};
    canvas.stroke_rect(shell, 2, Gray::Black);
    canvas.fill_rect({shell.right(), shell.y + 5, 4, 8}, Gray::Black);
    if (percent > 0) {
        const int fill = (shell.w - 6) * (percent > 100 ? 100 : percent) / 100;
        canvas.fill_rect({shell.x + 3, shell.y + 3, fill, shell.h - 6}, Gray::Black);
    }
    return shell.x;
}

}  // namespace

const char *tab_label(Tab tab)
{
    switch (tab) {
    case Tab::Companion:
        return "Companion";
    case Tab::Tools:
        return "Tools";
    case Tab::Settings:
        return "Settings";
    }
    return "";
}

void draw_text_centered(Canvas &canvas, const Rect &box, int baseline, const char *text, const gfx::Font &font,
                        Gray color)
{
    canvas.draw_text(box.x + (box.w - gfx::text_width(font, text)) / 2, baseline, text, font, color);
}

std::string fit_text(const std::string &text, const gfx::Font &font, int max_width)
{
    if (gfx::text_width(font, text.c_str()) <= max_width) {
        return text;
    }
    const int ellipsis = gfx::text_width(font, "…");
    std::string out;
    for (size_t at = 0; at < text.size();) {
        size_t end = at + 1;
        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
            ++end;
        }
        std::string longer = out + text.substr(at, end - at);
        if (gfx::text_width(font, longer.c_str()) + ellipsis > max_width) {
            break;
        }
        out = std::move(longer);
        at = end;
    }
    return out + "…";
}

void draw_status(Canvas &canvas, const StatusModel &status, HitList &targets)
{
    const int battery_left = draw_battery(canvas, canvas.width() - 24, 35, status.battery_percent);
    int title_room = battery_left - 24 - 24;
    int back_right = std::min(260, canvas.width() / 2);
    if (status.job != nullptr) {
        const int text_w = gfx::text_width(fonts::ui_sans_bold_22, status.job);
        const Rect pill = {battery_left - 24 - text_w - 28, 9, text_w + 28, 34};
        canvas.fill_round_rect(pill, 17, Gray::Black);
        canvas.draw_text(pill.x + 14, 34, status.job, fonts::ui_sans_bold_22, Gray::White);
        title_room = pill.x - 16 - 24;
        if (status.job_is_target) {
            // The strip's height, and a little either side; the title's back
            // target stops short of it.
            const int left = pill.x - 12;
            targets.add(kTargetStatusPill, {left, 0, pill.right() + 12 - left, kStatusHeight});
            back_right = std::min(back_right, left);
        }
    }
    // In portrait a long title gives way to the job and the battery.
    canvas.draw_text(24, 35, fit_text(status.title, fonts::ui_sans_bold_22, title_room).c_str(),
                     fonts::ui_sans_bold_22, Gray::Black);
    if (status.title_is_back) {
        targets.add(kTargetBack, {0, 0, back_right, kStatusHeight});
    }
    canvas.fill_rect({0, kStatusHeight - kRule, canvas.width(), kRule}, Gray::Black);
}

Rect tab_pill(const Canvas &canvas, const Rect &cell)
{
    const int inset = is_portrait(canvas) ? 6 : 12;
    return {cell.x + inset, cell.y + 10, cell.w - 2 * inset, cell.h - 20};
}

void draw_tabs(Canvas &canvas, Tab selected, HitList &targets)
{
    const int top = tab_top(canvas);
    canvas.fill_rect({0, top, canvas.width(), kRule}, Gray::Black);
    // Landscape: three equal tabs. Portrait: each tab gets its label's width
    // and an equal share of what's left.
    int widths[kTabCount];
    int used = 0;
    for (int i = 0; i < kTabCount; ++i) {
        widths[i] = is_portrait(canvas) ? gfx::text_width(fonts::ui_sans_bold_22, tab_label(static_cast<Tab>(i))) : 0;
        used += widths[i];
    }
    const int spare = canvas.width() - used;
    int x = 0;
    for (int i = 0; i < kTabCount; ++i) {
        const int tab_w = i == kTabCount - 1 ? canvas.width() - x : widths[i] + spare / kTabCount;
        const Rect cell = {x, top + kRule, tab_w, canvas.height() - top - kRule};
        x += tab_w;
        const Rect pill = tab_pill(canvas, cell);
        const bool active = static_cast<int>(selected) == i;
        if (active) {
            canvas.fill_round_rect(pill, 14, Gray::Black);
        }
        draw_text_centered(canvas, pill, pill.y + 38, tab_label(static_cast<Tab>(i)),
                           active ? fonts::ui_sans_bold_22 : fonts::ui_sans_20, active ? Gray::White : Gray::Black);
        // The whole cell is the touch target: on the device, tab taps often
        // land below the drawn pill, at the very bottom edge.
        targets.add(kTargetTabBase + i, cell);
    }
}

void draw_button(Canvas &canvas, const Rect &box, const char *label, bool filled)
{
    if (filled) {
        canvas.fill_round_rect(box, 16, Gray::Black);
    } else {
        canvas.stroke_round_rect(box, 16, 3, Gray::Black);
    }
    draw_text_centered(canvas, box, box.y + box.h / 2 + 8, label, fonts::ui_sans_bold_22,
                       filled ? Gray::White : Gray::Black);
}

void draw_focus_ring(Canvas &canvas, const Rect &target)
{
    canvas.stroke_round_rect(target.inset(-7), 20, 3, Gray::Black);
}

}  // namespace pip::ui
