#include "pip/ui/settings.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

#include "pip/gfx/fonts.h"
#include "pip/state/clock.h"
#include "pip/net/wire.h"
#include "pip/ui/chrome.h"
#include "pip/ui/qr.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;

constexpr int kButtonHeight = 60;
constexpr int kButtonGap = 16;

// The page's edges and where its buttons go: one row of four in landscape,
// two rows of two above the tab bar in portrait (plan §3.16).
struct Layout {
    explicit Layout(const Canvas &canvas)
        : portrait(is_portrait(canvas)),
          left(portrait ? 24 : 48),
          right(canvas.width() - left),
          bottom(tab_top(canvas))
    {
    }

    Rect button(int slot) const
    {
        if (!portrait) {
            const int w = (right - left - 3 * kButtonGap) / 4;
            return {left + slot * (w + kButtonGap), 314, w, kButtonHeight};
        }
        const int w = (right - left - kButtonGap) / 2;
        const int row = slot / 2;
        const int y = bottom - 24 - kButtonHeight - (1 - row) * (kButtonHeight + 28);
        return {left + (slot % 2) * (w + kButtonGap), y, w, kButtonHeight};
    }
    // Where text above the buttons must end.
    int text_bottom() const { return portrait ? button(0).y - 20 : 300; }

    bool portrait;
    int left;
    int right;
    int bottom;
};

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, {box.x - 6, box.y - 10, box.w + 12, box.h + 20});
}

int network_count(const NetView &net)
{
    int count = 0;
    for (const auto &name : net.networks) {
        count += name[0] != '\0' ? 1 : 0;
    }
    return count;
}

// The Wi-Fi page: the saved networks, each with Forget, Add Wi-Fi (the setup
// hotspot) and Forget all (the key goes too).
void draw_networks(Canvas &canvas, const SettingsView &view, HitList &targets)
{
    const Layout at(canvas);
    const NetView &net = *view.net;
    canvas.draw_text(at.left, 104, "Wi-Fi", fonts::ui_sans_bold_40, Gray::Black);
    if (!net.ready) {
        canvas.draw_wrapped(at.left, 156, at.right - at.left, 3,
                            "Pip's encrypted storage didn't open, so Wi-Fi can't be set up.", fonts::ui_sans_26,
                            Gray::Black);
        add_button(canvas, targets, kTargetNetworksBack, at.button(at.portrait ? 3 : 2), "Back", false);
        return;
    }
    char line[96];
    if (view.confirm_forget >= 0) {
        if (view.confirm_forget >= net::kMaxNetworks) {
            std::snprintf(line, sizeof(line), "Forget every network and the transcription key?");
        } else {
            std::snprintf(line, sizeof(line), "Forget %s?", net.networks[view.confirm_forget]);
        }
        canvas.draw_wrapped(at.left, 170, at.right - at.left, 3, line, fonts::ui_sans_26, Gray::Black);
        add_button(canvas, targets, kTargetForgetConfirm, at.button(0), "Forget", true);
        add_button(canvas, targets, kTargetForgetCancel, at.button(1), "Cancel", false);
        return;
    }
    int row = 0;
    for (int slot = 0; slot < net::kMaxNetworks; ++slot) {
        if (net.networks[slot][0] == '\0') {
            continue;
        }
        // 46 px apart, so the buttons' padded targets don't overlap.
        const int baseline = 152 + row * 46;
        const std::string name = fit_text(net.networks[slot], fonts::ui_sans_26, at.right - 160 - at.left);
        canvas.draw_text(at.left, baseline, name.c_str(), fonts::ui_sans_26, Gray::Black);
        add_button(canvas, targets, kTargetNetworkForget + slot, {at.right - 136, baseline - 30, 136, 40}, "Forget",
                   false);
        ++row;
    }
    if (row == 0) {
        canvas.draw_text(at.left, 152, "No networks saved.", fonts::ui_sans_26, Gray::Black);
    }
    const char *note = view.starting_setup ? "Starting the setup hotspot..." : net.result;
    if (note[0] != '\0' && row < net::kMaxNetworks) {
        canvas.draw_wrapped(at.left, 152 + (row == 0 ? 1 : row) * 46 - 6, at.right - at.left, at.portrait ? 2 : 1,
                            note, fonts::ui_sans_20, Gray::Black);
    }
    add_button(canvas, targets, kTargetWifiSetup, at.button(0),
               row < net::kMaxNetworks ? "Add Wi-Fi" : "Replace one", true);
    if (row > 0) {
        add_button(canvas, targets, kTargetWifiForget, at.button(1), "Forget all", false);
    }
    add_button(canvas, targets, kTargetNetworksBack, at.button(at.portrait ? 3 : 2), "Back", false);
}

void describe_service(const NetView &net, char *out, size_t size);

// Voice notes (plan §4.1): the minutes transcribed this month, and how long a
// recording stays on the card once its text has been saved as a note or its
// items added to a list. Waiting and unused notes are always kept.
void draw_voice_page(Canvas &canvas, const SettingsView &view, HitList &targets)
{
    const Layout at(canvas);
    canvas.draw_text(at.left, 104, "Voice notes", fonts::ui_sans_bold_40, Gray::Black);
    char line[112];
    if (view.usage_minutes < 0) {
        std::snprintf(line, sizeof(line), "Minutes transcribed: I need the clock to count them.");
    } else if (view.usage_minutes == 0) {
        std::snprintf(line, sizeof(line), "Nothing transcribed yet this month.");
    } else {
        std::snprintf(line, sizeof(line), "Transcribed this month: %d min", view.usage_minutes);
    }
    const int width = at.right - at.left;
    int y = 156;
    y += fonts::ui_sans_26.line_height * canvas.draw_wrapped(at.left, y, width, 2, line, fonts::ui_sans_26,
                                                             Gray::Black);
    if (view.net != nullptr) {
        char service[160];
        describe_service(*view.net, service, sizeof(service));
        y += 6 + fonts::ui_sans_20.line_height *
                     canvas.draw_wrapped(at.left, y + 6, width, at.portrait ? 3 : 2, service, fonts::ui_sans_20,
                                         Gray::Black);
    }
    const char *keep = view.keep_days == 0    ? "Recordings are kept until you delete them."
                       : view.keep_days == 30 ? "A recording goes 30 days after its text is used."
                                              : "A recording goes 7 days after its text is used.";
    y += 6 + fonts::ui_sans_20.line_height *
                 canvas.draw_wrapped(at.left, y + 6, width, 2, keep, fonts::ui_sans_20, Gray::Black);
    canvas.draw_wrapped(at.left, y + 8, width, at.portrait ? 5 : 3,
                        "Used means saved as a note or added to a list; that text stays. Notes still waiting, or "
                        "never used, are always kept.",
                        fonts::ui_sans_20, Gray::Black);
    add_button(canvas, targets, kTargetKeepAlways, at.button(0), "Always", view.keep_days == 0);
    add_button(canvas, targets, kTargetKeep30, at.button(1), "30 days", view.keep_days == 30);
    add_button(canvas, targets, kTargetKeep7, at.button(2), "7 days", view.keep_days == 7);
    add_button(canvas, targets, kTargetVoicePageBack, at.button(3), "Back", false);
}

// How Pip is held: portrait or landscape, and turned around for the other
// hand or the buttons' other side.
void draw_screen(Canvas &canvas, const SettingsView &view, HitList &targets)
{
    const Layout at(canvas);
    canvas.draw_text(at.left, 104, "Screen", fonts::ui_sans_bold_40, Gray::Black);
    const char *now = view.portrait ? (view.turned ? "Held upright, turned around." : "Held upright (portrait).")
                                    : (view.turned ? "Held sideways, turned around." : "Held sideways (landscape).");
    canvas.draw_text(at.left, 156, now, fonts::ui_sans_26, Gray::Black);
    const int width = at.right - at.left;
    int y = 156 + fonts::ui_sans_26.line_height + 8;
    y += fonts::ui_sans_20.line_height *
         canvas.draw_wrapped(at.left, y, width, 3,
                             "Choose how you like to hold me. Turn around puts my buttons on the other side.",
                             fonts::ui_sans_20, Gray::Black);
    // Holiday outfits (plan §3.11): a tick box; the whole line is the target.
    const int box = 28;
    const int top = y + 14;
    const Rect tick = {at.left, top, box, box};
    canvas.stroke_rect(tick, 3, Gray::Black);
    if (view.outfits) {
        canvas.line({tick.x + 6, tick.y + 15}, {tick.x + 12, tick.y + 21}, 4, Gray::Black);
        canvas.line({tick.x + 12, tick.y + 21}, {tick.x + 23, tick.y + 7}, 4, Gray::Black);
    }
    const int label_x = at.left + box + 14;
    const int label_lines =
        canvas.draw_wrapped(label_x, top + 22, at.right - label_x, 2, "Dress up for holidays and birthdays",
                            fonts::ui_sans_26, Gray::Black);
    const int line_h = fonts::ui_sans_26.line_height * std::max(label_lines, 1);
    targets.add(kTargetScreenOutfits, {at.left, top - 8, width, std::max(line_h, box) + 16});
    if (view.portrait) {
        canvas.draw_wrapped(at.left, top + std::max(line_h, box) + 34, width, 3,
                            "A life counter game for three or four still lies sideways.",
                            fonts::ui_sans_20, Gray::Black);
    }
    add_button(canvas, targets, kTargetScreenPortrait, at.button(0), "Portrait", view.portrait);
    add_button(canvas, targets, kTargetScreenLandscape, at.button(1), "Landscape", !view.portrait);
    add_button(canvas, targets, kTargetScreenTurn, at.button(2), "Turn around", false);
    add_button(canvas, targets, kTargetScreenBack, at.button(3), "Back", false);
}

// Who transcribes, in full, for the Voice notes page: the service and the
// end of its key or token (plan §3.15 shows no more than that).
void describe_service(const NetView &net, char *out, size_t size)
{
    if (net.voice_service[0] == '\0') {
        std::snprintf(out, size, "No transcription service yet: add your bridge on Pip's setup page.");
    } else if (std::strcmp(net.voice_service, "OpenAI") == 0) {
        std::snprintf(out, size, "Transcribed by OpenAI, with the key ending in %s.", net.key_hint);
    } else {
        std::snprintf(out, size, "Transcribed by your bridge at %s, with the token ending in %s.", net.voice_service,
                      net.key_hint);
    }
}

// The clock as the Clock page says it.
void clock_line(const SettingsView &view, char *out, size_t size)
{
    const NetView &net = *view.net;
    if (net.synced_at > 0) {
        const state::CivilTime t = state::to_local(view.zone, net.synced_at);
        char time[16];
        state::format_clock(t, view.twelve_hour, time, sizeof(time));
        std::snprintf(out, size, "Synced %04d-%02d-%02d %s", t.year, t.month, t.day, time);
    } else {
        std::snprintf(out, size, view.clock_known ? "From Pip's clock chip, not synced yet" : "Unknown until it syncs");
    }
}

// The list's short words for each section.
struct Values {
    char wifi[48];
    char clock[112];
    char screen[48];
    char voice[48];
    char phone[64];
    char about[96];
};

void make_values(const SettingsView &view, Values &out)
{
    const NetView &net = *view.net;
    const int saved = network_count(net);
    if (!net.ready) {
        std::snprintf(out.wifi, sizeof(out.wifi), "Storage unavailable");
    } else if (saved == 0) {
        std::snprintf(out.wifi, sizeof(out.wifi), "Not set up yet");
    } else {
        std::snprintf(out.wifi, sizeof(out.wifi), "%d network%s saved", saved, saved == 1 ? "" : "s");
    }
    if (net.synced_at > 0) {
        const state::CivilTime t = state::to_local(view.zone, net.synced_at);
        std::snprintf(out.clock, sizeof(out.clock), "Synced %04d-%02d-%02d, %s", t.year, t.month, t.day,
                      view.zone_short);
    } else {
        std::snprintf(out.clock, sizeof(out.clock), "%s, %s", view.clock_known ? "Not synced yet" : "Unknown",
                      view.zone_short);
    }
    std::snprintf(out.screen, sizeof(out.screen), "%s%s", view.portrait ? "Portrait" : "Landscape",
                  view.turned ? ", turned around" : "");
    if (net.voice_service[0] == '\0') {
        std::snprintf(out.voice, sizeof(out.voice), "No transcription yet");
    } else if (std::strcmp(net.voice_service, "OpenAI") == 0) {
        std::snprintf(out.voice, sizeof(out.voice), "OpenAI");
    } else {
        std::snprintf(out.voice, sizeof(out.voice), "Whisper bridge");
    }
    if (view.portal.open) {
        std::snprintf(out.phone, sizeof(out.phone), "Open at %s", view.portal.address);
    } else if (view.portal.joining) {
        std::snprintf(out.phone, sizeof(out.phone), "Joining your Wi-Fi...");
    } else if (!net.ready || !net.wifi_saved) {
        std::snprintf(out.phone, sizeof(out.phone), "Needs Wi-Fi first");
    } else {
        std::snprintf(out.phone, sizeof(out.phone), "Off");
    }
    const bool firmware = view.about.firmware[0] != '\0';
    const bool battery = view.battery_percent >= 0;
    if (firmware && battery) {
        std::snprintf(out.about, sizeof(out.about), "Firmware %s, battery %d%%", view.about.firmware,
                      view.battery_percent);
    } else if (battery) {
        std::snprintf(out.about, sizeof(out.about), "Battery %d%%", view.battery_percent);
    } else {
        std::snprintf(out.about, sizeof(out.about), "Firmware %s", firmware ? view.about.firmware : "unknown");
    }
}

// The list (the user's choice, 2026-11-23, after Seeed's firmware and
// CrossPoint): a row per section with its state and an arrow; the whole row
// is the target. Portrait gives each row two lines.
void draw_list(Canvas &canvas, const SettingsView &view, HitList &targets)
{
    Values values;
    make_values(view, values);
    struct Row {
        int id;
        const char *label;
        const char *value;
    };
    const Row rows[] = {
        {kTargetNetworks, "Wi-Fi", values.wifi},       {kTargetClockPage, "Clock", values.clock},
        {kTargetScreen, "Screen", values.screen},      {kTargetVoicePage, "Voice notes", values.voice},
        {kTargetPhonePage, "Phone page", values.phone}, {kTargetAboutPage, "About", values.about},
    };
    const bool portrait = is_portrait(canvas);
    const int left = portrait ? 24 : 48;
    const int right = canvas.width() - left;
    const char *arrow = "\xE2\x86\x92";
    const int arrow_x = right - gfx::text_width(fonts::ui_sans_bold_22, arrow);
    int top = kStatusHeight + 8;
    int row_h = (tab_top(canvas) - 8 - top) / 6;  // landscape: 56
    if (portrait) {
        canvas.draw_text(left, 104, "Settings", fonts::ui_sans_bold_40, Gray::Black);
        top = 124;
        row_h = 80;
    }
    constexpr int kLabelColumn = 190;  // landscape: values start after the labels
    for (int i = 0; i < 6; ++i) {
        const Row &row = rows[i];
        const int y = top + i * row_h;
        if (i > 0) {
            canvas.fill_rect({left, y, right - left, 1}, Gray::Black);
        }
        if (portrait) {
            canvas.draw_text(left, y + 34, row.label, fonts::ui_sans_bold_22, Gray::Black);
            const std::string value = fit_text(row.value, fonts::ui_sans_20, arrow_x - 16 - left);
            canvas.draw_text(left, y + 64, value.c_str(), fonts::ui_sans_20, Gray::Black);
            canvas.draw_text(arrow_x, y + 50, arrow, fonts::ui_sans_bold_22, Gray::Black);
        } else {
            const int baseline = y + row_h / 2 + 9;
            canvas.draw_text(left, baseline, row.label, fonts::ui_sans_bold_22, Gray::Black);
            const std::string value = fit_text(row.value, fonts::ui_sans_20, arrow_x - 20 - left - kLabelColumn);
            const int value_w = gfx::text_width(fonts::ui_sans_20, value.c_str());
            canvas.draw_text(arrow_x - 20 - value_w, baseline, value.c_str(), fonts::ui_sans_20, Gray::Black);
            canvas.draw_text(arrow_x, baseline, arrow, fonts::ui_sans_bold_22, Gray::Black);
        }
        targets.add(row.id, {0, y + 1, canvas.width(), row_h - 1});
    }
}

// The Clock page: when it was synced, the time zone (set from the phone
// page, which reads it from the browser) and Sync clock.
void draw_clock_page(Canvas &canvas, const SettingsView &view, HitList &targets)
{
    const Layout at(canvas);
    const NetView &net = *view.net;
    canvas.draw_text(at.left, 104, "Clock", fonts::ui_sans_bold_40, Gray::Black);
    const int width = at.right - at.left;
    char line[112];
    clock_line(view, line, sizeof(line));
    const int step = fonts::ui_sans_26.line_height;
    int y = 156;
    y += step * canvas.draw_wrapped(at.left, y, width, 2, line, fonts::ui_sans_26, Gray::Black) + 10;
    // The zone comes from the phone page, so its button needs the home Wi-Fi.
    const bool phone_busy = view.portal.open || view.portal.joining;
    const bool zone_button = net.ready && net.wifi_saved && !phone_busy;
    std::snprintf(line, sizeof(line), "Time zone: %s", view.zone_text);
    const Rect zone_box = {at.right - 136, y - 32, 136, 44};
    const int zone_lines = canvas.draw_wrapped(at.left, y, (zone_button ? zone_box.x - 16 : at.right) - at.left, 2,
                                               line, fonts::ui_sans_26, Gray::Black);
    if (zone_button) {
        add_button(canvas, targets, kTargetZoneChange, zone_box, net.zone_name[0] != '\0' ? "Change" : "Set", false);
    }
    y += step * std::max(zone_lines, 1) + 4;
    const char *note = net.result;
    if (!net.ready) {
        note = "Pip's encrypted storage didn't open, so the clock can't sync.";
    } else if (!net.wifi_saved) {
        note = "Pip sets its clock over your Wi-Fi. Set up Wi-Fi first.";
    } else if (net.activity == NetActivity::Syncing) {
        note = "Joining your Wi-Fi to set the clock...";
    } else if (note[0] == '\0') {
        note = "The phone page sets the time zone from your browser's.";
    }
    canvas.draw_wrapped(at.left, y, width, at.portrait ? 3 : 1, note, fonts::ui_sans_20, Gray::Black);
    if (net.ready && net.wifi_saved) {
        if (net.activity == NetActivity::Syncing) {
            draw_button(canvas, at.button(2), "Syncing...", false);  // no target while it runs
        } else {
            add_button(canvas, targets, kTargetClockSync, at.button(2), "Sync clock", false);
        }
    }
    add_button(canvas, targets, kTargetClockBack, at.button(3), "Back", false);
}

// The phone page (plan §4.1's LAN portal) in one place, as CrossPoint has its
// File Transfer: what it's for, Open, and once it's open a QR code for its
// address, the address spelled out, the PIN and Stop.
void draw_phone_page(Canvas &canvas, const SettingsView &view, HitList &targets)
{
    const Layout at(canvas);
    const NetView &net = *view.net;
    const PortalView &portal = view.portal;
    const int width = at.right - at.left;
    char line[112];
    if (portal.open) {
        std::snprintf(line, sizeof(line), "http://%s/", portal.address);
        int x = at.left;   // where the words go
        int y = 0;
        if (at.portrait) {
            canvas.draw_text(at.left, 100, "Phone page", fonts::ui_sans_bold_40, Gray::Black);
            constexpr int kQr = 264;
            const int qr = draw_qr(canvas, (canvas.width() - kQr) / 2, 112, kQr, line);
            y = qr > 0 ? 112 + qr + 30 : 150;
        } else {
            constexpr int kQr = 246;
            const int qr = draw_qr(canvas, at.left - 12, 60, kQr, line);
            x = qr > 0 ? at.left - 12 + qr + 20 : at.left;
            canvas.draw_text(x, 100, "Phone page", fonts::ui_sans_bold_40, Gray::Black);
            y = 140;
        }
        const int room = at.right - x;
        canvas.draw_text(x, y, "Scan the code, or open", fonts::ui_sans_20, Gray::Black);
        canvas.draw_text(x, y + 34, "http://pip.local", fonts::ui_sans_26, Gray::Black);
        std::snprintf(line, sizeof(line), "or http://%s", portal.address);
        canvas.draw_text(x, y + 68, fit_text(line, fonts::ui_sans_26, room).c_str(), fonts::ui_sans_26, Gray::Black);
        std::snprintf(line, sizeof(line), "PIN %s", portal.pin);
        canvas.draw_text(x, y + 118, line, fonts::ui_sans_bold_40, Gray::Black);
        canvas.draw_wrapped(x, y + 152, room, 2, "It closes after 10 quiet minutes, or with Stop.", fonts::ui_sans_20,
                            Gray::Black);
        add_button(canvas, targets, kTargetPhoneStop, at.button(2), "Stop", true);
        add_button(canvas, targets, kTargetPhoneBack, at.button(3), "Back", false);
        return;
    }
    canvas.draw_text(at.left, 104, "Phone page", fonts::ui_sans_bold_40, Gray::Black);
    int y = 150;
    y += fonts::ui_sans_26.line_height *
         canvas.draw_wrapped(at.left, y, width, 3, "Use Pip from a phone or computer on your Wi-Fi:", fonts::ui_sans_26,
                             Gray::Black);
    const char *uses[] = {
        "notes and lists, books, pictures and voice notes",
        "the weather place, time zone and your birthday",
        "backups, restores and firmware updates",
    };
    for (const char *use : uses) {
        canvas.fill_rect({at.left + 4, y - 9, 6, 6}, Gray::Black);
        y += fonts::ui_sans_20.line_height *
             canvas.draw_wrapped(at.left + 22, y, width - 22, 2, use, fonts::ui_sans_20, Gray::Black);
    }
    y += 10;
    const char *note = portal.line;
    bool can_open = false;
    if (!net.ready) {
        note = "Pip's encrypted storage didn't open, so the phone page can't start.";
    } else if (!net.wifi_saved) {
        note = "It needs your home Wi-Fi: set that up first.";
    } else if (portal.joining) {
        note = "Joining your Wi-Fi for the phone page...";
    } else if (net.activity == NetActivity::Listening) {
        note = "Pip is listening to Wi-Fi. Stop that first, in the Wi-Fi tool.";
    } else if (net.activity != NetActivity::Off) {
        note = "Pip's Wi-Fi is busy for a moment...";
    } else {
        can_open = true;
    }
    if (y <= at.text_bottom()) {
        canvas.draw_wrapped(at.left, y, width, at.portrait ? 3 : 1, note, fonts::ui_sans_20, Gray::Black);
    }
    if (net.ready && !net.wifi_saved) {
        add_button(canvas, targets, kTargetWifiSetup, at.button(2), "Set up Wi-Fi", true);
    } else if (can_open) {
        add_button(canvas, targets, kTargetPhoneOpen, at.button(2), "Open", true);
    } else if (portal.joining) {
        add_button(canvas, targets, kTargetPhoneStop, at.button(2), "Stop", false);
    }
    add_button(canvas, targets, kTargetPhoneBack, at.button(3), "Back", false);
}

// About (as both Seeed's firmware and CrossPoint have): the build, the
// battery, the card, Pip's age, the buttons, and the way back to Seeed's own
// firmware.
void draw_about_page(Canvas &canvas, const SettingsView &view, HitList &targets)
{
    const Layout at(canvas);
    const int width = at.right - at.left;
    canvas.draw_text(at.left, 104, "About", fonts::ui_sans_bold_40, Gray::Black);
    char battery[64];
    if (view.battery_percent < 0) {
        std::snprintf(battery, sizeof(battery), "Battery: unknown%s", view.about.usb ? ", on USB" : "");
    } else if (view.about.millivolts > 0) {
        std::snprintf(battery, sizeof(battery), "Battery: %d%%, %d.%02d V%s", view.battery_percent,
                      view.about.millivolts / 1000, (view.about.millivolts % 1000) / 10,
                      view.about.usb ? ", on USB" : "");
    } else {
        std::snprintf(battery, sizeof(battery), "Battery: %d%%%s", view.battery_percent,
                      view.about.usb ? ", on USB" : "");
    }
    char firmware[96];
    std::snprintf(firmware, sizeof(firmware), "Firmware: %s", view.about.firmware);
    char age[112];
    if (view.hatched_at > 0 && view.now > 0) {
        const state::CivilTime hatched = state::to_local(view.zone, view.hatched_at);
        state::CivilTime today = state::to_local(view.zone, view.now);
        state::CivilTime day = hatched;
        day.hour = day.minute = day.second = 0;
        today.hour = today.minute = today.second = 0;
        const int64_t days = std::max<int64_t>((state::to_epoch(today) - state::to_epoch(day)) / 86400, 0);
        if (days == 0) {
            std::snprintf(age, sizeof(age), "%s hatched today, %04d-%02d-%02d", view.pet_name, hatched.year,
                          hatched.month, hatched.day);
        } else {
            std::snprintf(age, sizeof(age), "%s hatched %04d-%02d-%02d, %d day%s ago", view.pet_name, hatched.year,
                          hatched.month, hatched.day, static_cast<int>(days), days == 1 ? "" : "s");
        }
    } else {
        std::snprintf(age, sizeof(age), "%s's hatch day: unknown until the clock is set", view.pet_name);
    }
    const char *lines[] = {
        firmware,
        battery,
        view.about.card ? "microSD card: in" : "microSD card: none found",
        age,
    };
    const int step = at.portrait ? fonts::ui_sans_26.line_height : 33;
    int y = at.portrait ? 156 : 142;
    for (const char *line : lines) {
        const int used = canvas.draw_wrapped(at.left, y, width, at.portrait ? 2 : 1, line, fonts::ui_sans_26,
                                             Gray::Black);
        y += step * std::max(used, 1) + (at.portrait ? 6 : 0);
    }
    const char *buttons = "Buttons: press OK for home, hold OK to talk, hold Up to go back, hold Up and Down to sleep.";
    const char *going_back = "Seeed's own firmware can be put back from seeedstudio.com/sticky/playground.";
    if (at.portrait) {
        y += 6;
        y += fonts::ui_sans_20.line_height *
             canvas.draw_wrapped(at.left, y, width, 3, buttons, fonts::ui_sans_20, Gray::Black);
        canvas.draw_wrapped(at.left, y + 8, width, 3, going_back, fonts::ui_sans_20, Gray::Black);
    } else {
        canvas.draw_wrapped(at.left, y - 6, width, 2, buttons, fonts::ui_sans_20, Gray::Black);
        // Beside Back: the button row's first three places.
        canvas.draw_wrapped(at.left, at.button(0).y + 24, at.button(3).x - 16 - at.left, 2, going_back,
                            fonts::ui_sans_20, Gray::Black);
    }
    add_button(canvas, targets, kTargetAboutBack, at.button(3), "Back", false);
}

}  // namespace

void draw_settings_content(Canvas &canvas, const SettingsView &view, HitList &targets)
{
    switch (view.page) {
    case SettingsPage::List:
        draw_list(canvas, view, targets);
        return;
    case SettingsPage::Wifi:
        draw_networks(canvas, view, targets);
        return;
    case SettingsPage::Clock:
        draw_clock_page(canvas, view, targets);
        return;
    case SettingsPage::Screen:
        draw_screen(canvas, view, targets);
        return;
    case SettingsPage::Voice:
        draw_voice_page(canvas, view, targets);
        return;
    case SettingsPage::Phone:
        draw_phone_page(canvas, view, targets);
        return;
    case SettingsPage::About:
        draw_about_page(canvas, view, targets);
        return;
    }
}

void draw_setup_content(Canvas &canvas, const NetView &net, HitList &targets)
{
    // A phone's camera joins the hotspot from the QR code; the same details
    // are spelled out beside it (landscape) or below it (portrait) for typing.
    const std::string payload = net::wifi_qr_payload(net.hotspot, net.passphrase);
    if (is_portrait(canvas)) {
        constexpr int kSide = 24;
        const int width = canvas.width() - 2 * kSide;
        canvas.draw_text(kSide, 100, "Set up Wi-Fi", fonts::ui_sans_bold_40, Gray::Black);
        constexpr int kQr = 190;
        const int qr = draw_qr(canvas, (canvas.width() - kQr) / 2, 112, kQr, payload.c_str());
        const int top = qr > 0 ? 112 + kQr + 34 : 150;
        canvas.draw_text(kSide, top, qr > 0 ? "1. Scan the code, or join" : "1. On your phone, join", fonts::ui_sans_26,
                         Gray::Black);
        canvas.draw_text(kSide, top + 44, fit_text(net.hotspot, fonts::ui_sans_bold_40, width).c_str(),
                         fonts::ui_sans_bold_40, Gray::Black);
        canvas.draw_text(kSide, top + 78, "using the password", fonts::ui_sans_26, Gray::Black);
        canvas.draw_text(kSide, top + 122, fit_text(net.passphrase, fonts::ui_sans_bold_40, width).c_str(),
                         fonts::ui_sans_bold_40, Gray::Black);
        // The PIN on its own line: beside its words it runs off the edge.
        canvas.draw_text(kSide, top + 160, "2. Then enter the PIN", fonts::ui_sans_26, Gray::Black);
        canvas.draw_text(kSide, top + 204, net.pin, fonts::ui_sans_bold_40, Gray::Black);
        const int hint = top + 236;
        const int used = canvas.draw_wrapped(kSide, hint, width, 2, "If the page doesn't open, go to http://192.168.4.1",
                                             fonts::ui_sans_20, Gray::Black);
        const Rect cancel = {canvas.width() - kSide - 172, tab_top(canvas) - 12 - 56, 172, 56};
        canvas.draw_wrapped(kSide, hint + used * fonts::ui_sans_20.line_height + 6, width, 2, net.setup_line,
                            fonts::ui_sans_bold_22, Gray::Black);
        add_button(canvas, targets, kTargetSetupCancel, cancel, "Cancel", false);
        return;
    }
    constexpr int kLeft = 48;
    const int qr = draw_qr(canvas, 548, 60, 230, payload.c_str());
    canvas.draw_text(kLeft, 100, "Set up Wi-Fi", fonts::ui_sans_bold_40, Gray::Black);
    canvas.draw_text(kLeft, 144, qr > 0 ? "1. Scan the code, or join" : "1. On your phone, join", fonts::ui_sans_26,
                     Gray::Black);
    canvas.draw_text(kLeft, 190, net.hotspot, fonts::ui_sans_bold_40, Gray::Black);
    canvas.draw_text(kLeft, 228, "using the password", fonts::ui_sans_26, Gray::Black);
    canvas.draw_text(kLeft, 274, net.passphrase, fonts::ui_sans_bold_40, Gray::Black);
    const int step_w = canvas.draw_text(kLeft, 316, "2. Then enter the PIN", fonts::ui_sans_26, Gray::Black);
    canvas.draw_text(kLeft + step_w + 16, 318, net.pin, fonts::ui_sans_bold_40, Gray::Black);

    constexpr int kTextWidth = 500;
    canvas.draw_wrapped(kLeft, 350, kTextWidth, 1, "If the page doesn't open, go to http://192.168.4.1",
                        fonts::ui_sans_20, Gray::Black);
    canvas.draw_wrapped(kLeft, 384, kTextWidth, 1, net.setup_line, fonts::ui_sans_bold_22, Gray::Black);

    add_button(canvas, targets, kTargetSetupCancel, {604, 316, 172, 64}, "Cancel", false);
}

}  // namespace pip::ui
