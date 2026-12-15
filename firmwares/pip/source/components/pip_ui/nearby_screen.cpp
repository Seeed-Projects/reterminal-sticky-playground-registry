#include "pip/ui/nearby_screen.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "pip/gfx/fonts.h"
#include "pip/social/stage1.h"
#include "pip/ui/chrome.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, {box.x - 6, box.y - 10, box.w + 12, box.h + 20});
}

// Relative "last seen", kept short.
void ago(int64_t now, int64_t then, char *out, size_t size)
{
    if (then <= 0 || now <= 0 || now < then) {
        std::snprintf(out, size, "seen");
        return;
    }
    const int64_t d = now - then;
    if (d < 60) {
        std::snprintf(out, size, "just now");
    } else if (d < 3600) {
        std::snprintf(out, size, "%dm ago", static_cast<int>(d / 60));
    } else if (d < 86400) {
        std::snprintf(out, size, "%dh ago", static_cast<int>(d / 3600));
    } else {
        std::snprintf(out, size, "%dd ago", static_cast<int>(d / 86400));
    }
}

int bars_for(int8_t rssi)
{
    if (rssi >= -55) {
        return 4;
    }
    if (rssi >= -67) {
        return 3;
    }
    if (rssi >= -78) {
        return 2;
    }
    if (rssi >= -88) {
        return 1;
    }
    return 0;
}

// Four signal bars, right-aligned, growing in height.
void draw_bars(Canvas &canvas, int right, int baseline, int level)
{
    constexpr int kBarW = 6;
    constexpr int kGap = 3;
    for (int i = 0; i < 4; ++i) {
        const int h = 6 + i * 5;
        const Rect bar = {right - (4 - i) * (kBarW + kGap), baseline - h, kBarW, h};
        canvas.fill_rect(bar, i < level ? Gray::Black : Gray::Light);
    }
}

void draw_reset_confirm(Canvas &canvas, const Rect &area, HitList &targets)
{
    const int cx = area.x + area.w / 2;
    canvas.draw_text(area.x + 24, area.y + area.h / 2 - 60, "Give Pip a new identity?", fonts::ui_sans_bold_22,
                     Gray::Black);
    canvas.draw_text(area.x + 24, area.y + area.h / 2 - 24, "Pips who have met Pip won't recognise it, and",
                     fonts::ui_sans_20, Gray::Black);
    canvas.draw_text(area.x + 24, area.y + area.h / 2 + 2, "Pip starts fresh. The Pips met are kept.", fonts::ui_sans_20,
                     Gray::Black);
    const int by = area.y + area.h / 2 + 40;
    add_button(canvas, targets, kTargetNearbyResetYes, {cx - 200, by, 180, 48}, "New identity", true);
    add_button(canvas, targets, kTargetNearbyResetNo, {cx + 20, by, 120, 48}, "Keep it", false);
}

}  // namespace

void draw_nearby_content(Canvas &canvas, const NearbyView &view, HitList &targets)
{
    const Rect area = content_area(canvas);
    constexpr int kMargin = 24;
    const int x0 = area.x + kMargin;
    const int right = area.x + area.w - kMargin;

    if (view.confirm_reset) {
        draw_reset_confirm(canvas, area, targets);
        return;
    }

    // Identity.
    char label[16];
    social::short_label(view.pip_id, label, sizeof(label));
    char line[64];
    std::snprintf(line, sizeof(line), "You are %s", label);
    canvas.draw_text(x0, area.y + 34, line, fonts::ui_sans_bold_22, Gray::Black);
    canvas.draw_text(x0, area.y + 64,
                     view.discoverable ? "Other Pips nearby can see you." : "Hidden: other Pips can't see you.",
                     fonts::ui_sans_20, Gray::Black);

    // Discoverable toggle and Look around.
    const int btn_y = area.y + 84;
    const int btn_h = 48;
    const int btn_w = (area.w - 2 * kMargin - 14) / 2;
    char disc[24];
    std::snprintf(disc, sizeof(disc), "Visible: %s", view.discoverable ? "on" : "off");
    add_button(canvas, targets, kTargetNearbyDiscoverable, {x0, btn_y, btn_w, btn_h}, disc, view.discoverable);
    add_button(canvas, targets, kTargetNearbyLook, {x0 + btn_w + 14, btn_y, btn_w, btn_h},
               view.scanning ? "Looking..." : "Look around", view.scanning);

    // Heading / status line for the list. The journal is shared: Pips come from
    // Look around (BLE), Pwnagotchis from the Wi-Fi Listen tool (plan §4.2).
    const size_t count = view.met != nullptr ? view.met->size() : 0;
    size_t pwns = 0;
    for (size_t i = 0; i < count; ++i) {
        if (view.met->at(i).kind == social::PeerKind::Pwnagotchi) {
            ++pwns;
        }
    }
    const size_t pips = count - pwns;
    const int head_y = btn_y + btn_h + 34;
    char head[56];
    if (view.scanning) {
        std::snprintf(head, sizeof(head), "Looking for Pips nearby...");
    } else if (count == 0) {
        std::snprintf(head, sizeof(head), "No companions met yet.");
    } else if (pwns > 0 && pips > 0) {
        std::snprintf(head, sizeof(head), "%u Pip%s, %u Pwnagotchi%s met", static_cast<unsigned>(pips),
                      pips == 1 ? "" : "s", static_cast<unsigned>(pwns), pwns == 1 ? "" : "s");
    } else if (pwns > 0) {
        std::snprintf(head, sizeof(head), "%u Pwnagotchi%s met", static_cast<unsigned>(pwns), pwns == 1 ? "" : "s");
    } else {
        const size_t mutual = view.met->mutual_count();
        if (mutual > 0) {
            std::snprintf(head, sizeof(head), "%u Pip%s met, %u mutual", static_cast<unsigned>(pips),
                          pips == 1 ? "" : "s", static_cast<unsigned>(mutual));
        } else {
            std::snprintf(head, sizeof(head), "%u Pip%s met", static_cast<unsigned>(pips), pips == 1 ? "" : "s");
        }
    }
    canvas.draw_text(x0, head_y, head, fonts::ui_sans_bold_22, Gray::Black);

    // Reset-identity button in the footer.
    const int footer_y = area.y + area.h - 56;
    add_button(canvas, targets, kTargetNearbyReset, {x0, footer_y, 190, 44}, "New identity", false);

    // The Pips met, newest first, as many as fit above the footer.
    const int row_top = head_y + 20;
    const int row_h = 58;
    const int list_bottom = footer_y - 14;
    const int max_rows = std::max(0, (list_bottom - row_top) / row_h);
    if (count == 0 && !view.scanning) {
        canvas.draw_text(x0, row_top + 24, "Tap Look around to meet nearby Pips.", fonts::ui_sans_20, Gray::Black);
        return;
    }
    const size_t shown = std::min(static_cast<size_t>(max_rows), count);
    for (size_t i = 0; i < shown; ++i) {
        const social::Encounter &e = view.met->at(i);
        const int y = row_top + static_cast<int>(i) * row_h;
        // A row that is the last visible one but hides more becomes a "+N more".
        if (i + 1 == shown && count > shown) {
            char more[32];
            std::snprintf(more, sizeof(more), "+%u more", static_cast<unsigned>(count - shown + 1));
            canvas.draw_text(x0, y + 24, more, fonts::ui_sans_20, Gray::Black);
            break;
        }
        const bool is_pwn = e.kind == social::PeerKind::Pwnagotchi;
        char name[28];
        if (!e.name.empty()) {
            std::snprintf(name, sizeof(name), "%s", e.name.c_str());
        } else if (is_pwn) {
            std::snprintf(name, sizeof(name), "a Pwnagotchi");
        } else {
            social::short_label(e.peer_id, name, sizeof(name));
        }
        canvas.draw_text(x0, y + 22, name, fonts::ui_sans_bold_22, Gray::Black);
        char meta[56];
        char when[16];
        ago(view.now, e.last_seen, when, sizeof(when));
        if (is_pwn) {
            std::snprintf(meta, sizeof(meta), "Pwnagotchi - seen %ux - %s", static_cast<unsigned>(e.count), when);
        } else if (e.mutual == social::Mutual::Yes) {
            std::snprintf(meta, sizeof(meta), "met you - seen %ux - %s", static_cast<unsigned>(e.count), when);
        } else {
            std::snprintf(meta, sizeof(meta), "seen %ux - %s", static_cast<unsigned>(e.count), when);
        }
        canvas.draw_text(x0, y + 46, meta, fonts::ui_sans_20, Gray::Dark);
        draw_bars(canvas, right, y + 34, bars_for(e.best_rssi));
        canvas.fill_rect({x0, y + row_h - 6, right - x0, 1}, Gray::Light);
    }
}

}  // namespace pip::ui
