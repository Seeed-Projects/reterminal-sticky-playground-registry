#include "pip/ui/wifi_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "pip/gfx/font.h"
#include "pip/gfx/fonts.h"
#include "pip/ui/chrome.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Point;
using gfx::Rect;
namespace fonts = gfx::fonts;

constexpr int kLeft = 24;
constexpr int kRowTop = 150;
constexpr int kRowHeight = 42;
constexpr int kStepTop = 146;
constexpr int kStepHeight = 34;
constexpr int kDetailX = 176;  // past the longest step name, "Internet"
// Portrait (plan §3.16): Scan or Check on a second row under the two views'
// buttons, two lines per network, and the pages in a footer row.
constexpr int kPortraitActionY = 130;  // clear of the Connection button's padded target
constexpr int kPortraitRowTop = 200;
constexpr int kPortraitRowHeight = 64;
constexpr int kPortraitStepTop = 190;
constexpr int kPagerH = 46;

int footer_y(const Canvas &canvas)
{
    return tab_top(canvas) - 16 - kPagerH;
}

// Scan or Check: in the header's right end (landscape) or the row below (portrait).
Rect action_box(const Canvas &canvas)
{
    const int right = canvas.width() - kLeft;
    return is_portrait(canvas) ? Rect{right - 170, kPortraitActionY, 170, 46} : Rect{right - 170, 62, 170, 46};
}

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, {box.x - 4, box.y - 6, box.w + 8, box.h + 12});
}

bool saved_name(const net::Status &net, const char *ssid)
{
    for (const auto &name : net.networks) {
        if (ssid[0] != '\0' && std::strcmp(name, ssid) == 0) {
            return true;
        }
    }
    return false;
}

// Four bars, filled up to the signal's strength.
void draw_bars(Canvas &canvas, int x, int baseline, int rssi)
{
    const int bars = net::signal_bars(rssi);
    for (int i = 0; i < 4; ++i) {
        const int h = 6 + i * 5;
        const Rect bar = {x + i * 7, baseline - h, 5, h};
        if (i < bars) {
            canvas.fill_rect(bar, Gray::Black);
        } else {
            canvas.stroke_rect(bar, 1, Gray::Black);
        }
    }
}

void draw_pill(Canvas &canvas, int x, int baseline, const char *text, bool filled)
{
    const int w = gfx::text_width(fonts::ui_sans_20, text) + 16;
    const Rect box = {x, baseline - 19, w, 26};
    if (filled) {
        canvas.fill_round_rect(box, 13, Gray::Black);
    } else {
        canvas.stroke_round_rect(box, 13, 2, Gray::Black);
    }
    canvas.draw_text(x + 8, baseline, text, fonts::ui_sans_20, filled ? Gray::White : Gray::Black);
}

// A step's state: a tick, a cross, "!", "…" while running, a ring while waiting, a dash when skipped.
void draw_outcome(Canvas &canvas, int cx, int cy, net::Outcome outcome)
{
    switch (outcome) {
    case net::Outcome::Passed:
        canvas.line({cx - 8, cy}, {cx - 2, cy + 7}, 3, Gray::Black);
        canvas.line({cx - 2, cy + 7}, {cx + 9, cy - 7}, 3, Gray::Black);
        break;
    case net::Outcome::Failed:
        canvas.line({cx - 7, cy - 7}, {cx + 7, cy + 7}, 3, Gray::Black);
        canvas.line({cx - 7, cy + 7}, {cx + 7, cy - 7}, 3, Gray::Black);
        break;
    case net::Outcome::Warning:
        canvas.fill_circle(cx, cy, 11, Gray::Black);
        canvas.draw_text(cx - 3, cy + 8, "!", fonts::ui_sans_bold_22, Gray::White);
        break;
    case net::Outcome::Running:
        canvas.draw_text(cx - 10, cy + 6, "…", fonts::ui_sans_bold_22, Gray::Black);
        break;
    case net::Outcome::Waiting:
        canvas.stroke_ellipse(cx, cy, 7, 7, 2, Gray::Black);
        break;
    case net::Outcome::Skipped:
        canvas.fill_rect({cx - 7, cy - 1, 14, 3}, Gray::Black);
        break;
    }
}

void draw_nearby(Canvas &canvas, const WifiView &view, HitList &targets)
{
    const net::Status &net = *view.net;
    const net::Survey &survey = *view.survey;
    const bool portrait = is_portrait(canvas);
    const int right = canvas.width() - kLeft;
    const bool scanning = net.activity == net::Activity::Surveying;
    if (scanning) {
        draw_button(canvas, action_box(canvas), "Scanning...", false);
    } else if (net.activity == net::Activity::Off) {
        add_button(canvas, targets, kTargetWifiScan, action_box(canvas), survey.revision ? "Scan again" : "Scan", true);
    }
    char line[128];
    if (survey.revision == 0) {
        std::snprintf(line, sizeof(line), scanning ? "Listening on every channel..." : "No scan yet.");
    } else if (!survey.ok) {
        std::snprintf(line, sizeof(line), "The scan didn't work. Try again.");
    } else {
        const int64_t age = view.now > 0 && view.surveyed_at > 0 ? view.now - view.surveyed_at : -1;
        char when[40] = "";
        if (age >= 120) {
            std::snprintf(when, sizeof(when), ", %ld min ago", static_cast<long>(age / 60));
        }
        std::snprintf(line, sizeof(line), "%d network%s, %d new to Pip%s.", survey.found, survey.found == 1 ? "" : "s",
                      view.new_count, when);
    }
    canvas.draw_text(kLeft, portrait ? kPortraitRowTop - 14 : 136, fit_text(line, fonts::ui_sans_20, right - kLeft).c_str(),
                     fonts::ui_sans_20, Gray::Black);

    const int per_page = std::max(1, view.rows_per_page);
    const int pages = wifi_pages(view);
    const int page = std::clamp(view.page, 0, std::max(0, pages - 1));
    if (pages > 1) {
        char label[24];
        std::snprintf(label, sizeof(label), "%d/%d", page + 1, pages);
        const int y = portrait ? footer_y(canvas) : 112;
        const int h = portrait ? kPagerH : 34;
        const Rect up = {right - 136, y, 64, h};
        const Rect down = {right - 64, y, 64, h};
        if (page > 0) {
            add_button(canvas, targets, kTargetWifiUp, up, "↑", false);
        }
        if (page < pages - 1) {
            add_button(canvas, targets, kTargetWifiDown, down, "↓", false);
        }
        canvas.draw_text(up.x - 12 - gfx::text_width(fonts::ui_sans_20, label), y + h / 2 + 7, label,
                         fonts::ui_sans_20, Gray::Black);
    }
    for (int row = 0; row < per_page; ++row) {
        const int i = page * per_page + row;
        if (i >= survey.count) {
            break;
        }
        const net::Network &n = survey.networks[i];
        const int top = portrait ? kPortraitRowTop + row * kPortraitRowHeight : kRowTop + row * kRowHeight;
        const int baseline = top + 30;
        canvas.fill_rect({kLeft, top, right - kLeft, 1}, Gray::Black);
        const bool hidden = n.ssid[0] == '\0';
        const gfx::Font &name_font = hidden ? fonts::ui_sans_20 : fonts::ui_sans_bold_22;
        const std::string name = fit_text(hidden ? "(hidden)" : n.ssid, name_font, portrait ? right - kLeft - 90 : 360);
        const int name_w = canvas.draw_text(kLeft, baseline, name.c_str(), name_font, Gray::Black);
        if (view.is_new != nullptr && view.is_new[i]) {
            draw_pill(canvas, kLeft + name_w + 10, baseline, "new", true);
        } else if (saved_name(*view.net, n.ssid)) {
            draw_pill(canvas, kLeft + name_w + 10, baseline, "saved", false);
        }
        // Landscape: the channel, signal and security in columns on the same
        // line. Portrait: on a second line under the name.
        const int detail_x = portrait ? kLeft : 470;
        const int detail_y = portrait ? baseline + 26 : baseline;
        char text[24];
        std::snprintf(text, sizeof(text), "ch %u", static_cast<unsigned>(n.channel));
        canvas.draw_text(detail_x, detail_y, text, fonts::ui_sans_20, Gray::Black);
        draw_bars(canvas, detail_x + 70, detail_y, n.rssi);
        std::snprintf(text, sizeof(text), "%d", n.rssi);
        canvas.draw_text(detail_x + 104, detail_y, text, fonts::ui_sans_20, Gray::Black);
        canvas.draw_text(detail_x + 162, detail_y, net::security_name(n.security), fonts::ui_sans_20, Gray::Black);
    }
}

void draw_connection(Canvas &canvas, const WifiView &view, HitList &targets)
{
    const net::Status &net = *view.net;
    const net::Diagnosis &check = *view.diagnosis;
    const bool portrait = is_portrait(canvas);
    const int right = canvas.width() - kLeft;
    if (!net.wifi_saved) {
        canvas.draw_wrapped(kLeft, 150, right - kLeft, portrait ? 5 : 3,
                            "Set up Wi-Fi in Settings first. The check joins a saved network.", fonts::ui_sans_26,
                            Gray::Black);
        return;
    }
    if (check.running || net.activity == net::Activity::Checking) {
        draw_button(canvas, action_box(canvas), "Checking...", false);
    } else if (net.activity == net::Activity::Off) {
        add_button(canvas, targets, kTargetWifiCheck, action_box(canvas), check.revision ? "Check again" : "Check", true);
    }
    const int step_top = portrait ? kPortraitStepTop : kStepTop;
    if (check.revision == 0) {
        canvas.draw_wrapped(kLeft, step_top + 4, right - kLeft, portrait ? 8 : 4,
                            "Joins a saved network, then tests the address, names, the router, the internet and "
                            "sign-in pages, then watches the signal for a minute.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }
    for (int i = 0; i < net::Diagnosis::kSteps; ++i) {
        const int top = step_top + i * kStepHeight;
        draw_outcome(canvas, kLeft + 12, top + 14, check.outcomes[i]);
        canvas.draw_text(kLeft + 32, top + 22, net::step_name(static_cast<net::Step>(i)), fonts::ui_sans_bold_22,
                         Gray::Black);
        const std::string detail = fit_text(check.details[i], fonts::ui_sans_20, right - kDetailX);
        canvas.draw_text(kDetailX, top + 22, detail.c_str(), fonts::ui_sans_20, Gray::Black);
    }
    // The signal: one sample every 2 s, scaled -90 to -30 dBm. Portrait puts
    // its range under the chart.
    const int top = step_top + net::Diagnosis::kSteps * kStepHeight + 4;
    canvas.draw_text(kLeft + 32, top + 30, "Signal", fonts::ui_sans_bold_22, Gray::Black);
    const Rect chart = {kDetailX, top + 4, portrait ? right - kDetailX : 420, portrait ? 60 : 40};
    for (int x = chart.x; x <= chart.right(); x += 4) {
        canvas.set_pixel(x, chart.bottom(), Gray::Black);
    }
    if (check.signal_count == 0) {
        canvas.draw_text(chart.x, top + 30, check.running ? "after the tests..." : "-", fonts::ui_sans_20, Gray::Black);
        return;
    }
    int low = 127;
    int high = -128;
    Point previous;
    for (int i = 0; i < check.signal_count; ++i) {
        const int rssi = std::clamp<int>(check.signal[i], -90, -30);
        const Point point = {chart.x + i * chart.w / (net::Diagnosis::kSignalSamples - 1),
                             chart.bottom() - (rssi + 90) * chart.h / 60};
        if (i > 0) {
            canvas.line(previous, point, 3, Gray::Black);
        } else {
            canvas.fill_circle(point.x, point.y, 2, Gray::Black);
        }
        previous = point;
        low = std::min<int>(low, check.signal[i]);
        high = std::max<int>(high, check.signal[i]);
    }
    char range[32];
    std::snprintf(range, sizeof(range), "%d to %d dBm", low, high);
    if (portrait) {
        canvas.draw_text(chart.x, chart.bottom() + 28, range, fonts::ui_sans_20, Gray::Black);
    } else {
        canvas.draw_text(chart.right() + 16, top + 30, range, fonts::ui_sans_20, Gray::Black);
    }
}

// Listening: where the chart, its labels and the networks with something to show go.
struct ListenLayout {
    int summary_y;
    int summary_w;
    Rect all;     // "All channels", while staying on one
    Rect chart;   // the bars stand on its bottom edge
    int labels_y;
    int caption_y;
    Rect capture;  // the capture controls (a button and the filter, or the status)
    Rect events;   // the counts, then the networks
};

ListenLayout listen_layout(const Canvas &canvas, bool all_button)
{
    const int right = canvas.width() - kLeft;
    if (is_portrait(canvas)) {
        const int bottom = tab_top(canvas) - 8;
        return {206, right - kLeft, {kLeft, kPortraitActionY, 200, 46}, {kLeft, 240, right - kLeft, 160}, 426, 456,
                {kLeft, 464, right - kLeft, 46}, {kLeft, 516, right - kLeft, bottom - 516}};
    }
    return {136, all_button ? 408 : right - kLeft, {right - 170, 122, 170, 40}, {kLeft, 180, 420, 150}, 356, 390,
            {470, 176, right - 470, 44}, {470, 226, right - 470, kTabTop - 4 - 226}};
}

// "512 KB", "3.4 MB": a capture's size on the card.
void format_size(char *out, size_t size, uint64_t bytes)
{
    if (bytes < 1024) {
        std::snprintf(out, size, "%u B", static_cast<unsigned>(bytes));
    } else if (bytes < 1024 * 1024) {
        std::snprintf(out, size, "%u KB", static_cast<unsigned>((bytes + 512) / 1024));
    } else {
        std::snprintf(out, size, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    }
}

const char *filter_label(net::CaptureFilter filter)
{
    switch (filter) {
    case net::CaptureFilter::Management:
        return "Mgmt only";
    case net::CaptureFilter::OneNetwork:
        return "One network";
    default:
        return "All frames";
    }
}

// A short tag for the capture status, where space is tight.
const char *filter_tag(net::CaptureFilter filter)
{
    switch (filter) {
    case net::CaptureFilter::Management:
        return "mgmt";
    case net::CaptureFilter::OneNetwork:
        return "1 net";
    default:
        return "all";
    }
}

// The capture controls, inside the band: a Capture / Stop capture button, and
// either the filter chip (before capturing) or the running status. `pending`
// is the filter the user has chosen for the next capture.
void draw_capture(Canvas &canvas, const net::Listening &heard, net::CaptureFilter pending, const ListenLayout &at,
                  HitList &targets)
{
    const Rect &band = at.capture;
    const int button_w = std::min(170, band.w - 150);
    const Rect button = {band.x, band.y, button_w, band.h};
    const Rect rest = {band.x + button_w + 10, band.y, band.w - button_w - 10, band.h};
    if (heard.capturing) {
        add_button(canvas, targets, kTargetWifiCapture, button, "Stop capture", true);
        char first[32];
        char second[32];
        if (heard.capture_error) {
            std::snprintf(first, sizeof(first), "Card error;");
            std::snprintf(second, sizeof(second), "capture stopped.");
        } else {
            char size[20];
            format_size(size, sizeof(size), heard.capture_bytes);
            std::snprintf(first, sizeof(first), "%s: %u%s", filter_tag(heard.capture_filter),
                          static_cast<unsigned>(heard.capture_records), heard.capture_dropped > 0 ? "*" : "");
            std::snprintf(second, sizeof(second), "%s%s", size, heard.capture_files > 1 ? ", more" : "");
        }
        canvas.draw_text(rest.x, rest.y + 18, fit_text(first, fonts::ui_sans_20, rest.w).c_str(), fonts::ui_sans_20,
                         Gray::Black);
        canvas.draw_text(rest.x, rest.y + 40, fit_text(second, fonts::ui_sans_20, rest.w).c_str(), fonts::ui_sans_20,
                         Gray::Black);
    } else {
        add_button(canvas, targets, kTargetWifiCapture, button, "Capture", false);
        add_button(canvas, targets, kTargetWifiCaptureFilter, rest, filter_label(pending), false);
    }
}

void format_duration(char *out, size_t size, uint32_t seconds)
{
    if (seconds < 60) {
        std::snprintf(out, size, "%u s", static_cast<unsigned>(seconds));
    } else if (seconds % 60 == 0) {
        std::snprintf(out, size, "%u min", static_cast<unsigned>(seconds / 60));
    } else {
        std::snprintf(out, size, "%u min %u s", static_cast<unsigned>(seconds / 60), static_cast<unsigned>(seconds % 60));
    }
}

// "burst of 32, 40 deauth, 2 handshakes, ch 6"
void describe(char *out, size_t size, const net::NotableNetwork &n)
{
    out[0] = '\0';
    size_t used = 0;
    const auto add = [&](const char *format, unsigned value) {
        if (used >= size) {
            return;
        }
        if (used > 0) {
            used += static_cast<size_t>(std::snprintf(out + used, size - used, ", "));
        }
        if (used < size) {
            used += static_cast<size_t>(std::snprintf(out + used, size - used, format, value));
        }
    };
    if (n.most >= net::kBurstFrames) {
        add("burst of %u", n.most);
    }
    if (n.deauth > 0) {
        add("%u deauth", n.deauth);
    }
    if (n.disassoc > 0) {
        add("%u disassoc", n.disassoc);
    }
    if (n.handshakes > 0) {
        add(n.handshakes == 1 ? "%u handshake" : "%u handshakes", n.handshakes);
    } else if (n.eapol > 0) {
        add("%u EAPOL", n.eapol);
    }
    if (n.channel > 0) {
        add("ch %u", n.channel);
    }
}

void draw_listen(Canvas &canvas, const WifiView &view, HitList &targets)
{
    const net::Status &net = *view.net;
    const net::Listening &heard = *view.listening;
    const bool portrait = is_portrait(canvas);
    const bool running = heard.running || net.activity == net::Activity::Listening;
    const bool pinned = running && heard.pinned != 0;
    const ListenLayout at = listen_layout(canvas, pinned);
    if (running) {
        add_button(canvas, targets, kTargetWifiListenStop, action_box(canvas), "Stop", true);
    } else if (net.activity == net::Activity::Off) {
        add_button(canvas, targets, kTargetWifiListenStart, action_box(canvas), heard.revision ? "Listen again" : "Listen",
                   true);
    }
    if (pinned) {
        add_button(canvas, targets, kTargetWifiAllChannels, at.all, "All channels", false);
    }

    if (heard.revision == 0 && !running) {
        canvas.draw_wrapped(kLeft, portrait ? at.summary_y + 10 : 160, canvas.width() - 2 * kLeft, portrait ? 12 : 6,
                            "Pip listens without sending anything, channels 1 to 11 in turn: how busy each one is, "
                            "bursts of deauth frames, and devices joining networks (EAPOL handshakes). Up to 10 "
                            "minutes. Tap a channel to stay on it.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }

    char line[128];
    char took[24];
    format_duration(took, sizeof(took), heard.seconds);
    if (running && heard.pinned != 0) {
        const unsigned there = heard.networks_on[heard.pinned];
        std::snprintf(line, sizeof(line), "Channel %u: %s, %u network%s there.",
                      static_cast<unsigned>(heard.pinned), took, there, there == 1 ? "" : "s");
    } else if (running) {
        std::snprintf(line, sizeof(line), "Channels 1 to 11: %s, %u network%s.", took,
                      static_cast<unsigned>(heard.networks), heard.networks == 1 ? "" : "s");
    } else {
        std::snprintf(line, sizeof(line), "%s %s: %u network%s.", heard.capped ? "Stopped at" : "Listened", took,
                      static_cast<unsigned>(heard.networks), heard.networks == 1 ? "" : "s");
    }
    canvas.draw_text(kLeft, at.summary_y, fit_text(line, fonts::ui_sans_20, at.summary_w).c_str(), fonts::ui_sans_20,
                     Gray::Black);

    // Frames a second on each channel, as square roots so a quiet channel
    // still shows beside a busy one. Each column is a target: stay on it.
    const Rect &chart = at.chart;
    const int slots = net::kHopLast - net::kHopFirst + 1;
    const int slot_w = chart.w / slots;
    int busiest = 0;
    unsigned top_rate = 0;
    for (int c = net::kHopFirst; c <= net::kHopLast; ++c) {
        if (heard.rate[c] > top_rate) {
            top_rate = heard.rate[c];
            busiest = c;
        }
    }
    const double scale = std::sqrt(static_cast<double>(std::max(top_rate, 10u)));
    for (int x = chart.x; x <= chart.right(); x += 4) {
        canvas.set_pixel(x, chart.bottom(), Gray::Black);
    }
    for (int c = net::kHopFirst; c <= net::kHopLast; ++c) {
        const int x = chart.x + (c - net::kHopFirst) * slot_w;
        const int h = static_cast<int>(std::lround(chart.h * std::sqrt(static_cast<double>(heard.rate[c])) / scale));
        if (h > 0) {
            canvas.fill_rect({x + (slot_w - 26) / 2, chart.bottom() - h, 26, h}, Gray::Black);
        }
        char label[4];
        std::snprintf(label, sizeof(label), "%d", c);
        const Rect cell = {x, at.labels_y - 22, slot_w, 30};
        if (pinned && c == heard.pinned) {
            canvas.fill_round_rect({x + 3, at.labels_y - 21, slot_w - 6, 28}, 8, Gray::Black);
            draw_text_centered(canvas, cell, at.labels_y, label, fonts::ui_sans_bold_22, Gray::White);
        } else {
            draw_text_centered(canvas, cell, at.labels_y, label, fonts::ui_sans_20, Gray::Black);
        }
        targets.add(kTargetWifiChannel + c, {x, chart.y - 10, slot_w, at.labels_y + 10 - (chart.y - 10)});
    }
    if (top_rate == 0) {
        std::snprintf(line, sizeof(line), "Nothing heard yet.");
    } else {
        std::snprintf(line, sizeof(line), "Busiest: channel %d, %u frames a second.", busiest, top_rate);
    }
    canvas.draw_text(kLeft, at.caption_y, fit_text(line, fonts::ui_sans_20, chart.w).c_str(), fonts::ui_sans_20,
                     Gray::Black);

    // Capture to the card: a button, the filter, and (while running) the size.
    if (running) {
        draw_capture(canvas, heard, view.capture_filter, at, targets);
    }
    const bool pick_network = running && !heard.capturing;

    // The counts, then the networks they came from (names on this screen only).
    const Rect &events = at.events;
    int y = events.y + 20;
    std::snprintf(line, sizeof(line), "Deauth %u, disassoc %u", static_cast<unsigned>(heard.deauth),
                  static_cast<unsigned>(heard.disassoc));
    canvas.draw_text(events.x, y, fit_text(line, fonts::ui_sans_bold_22, events.w).c_str(), fonts::ui_sans_bold_22,
                     Gray::Black);
    y += 28;
    std::snprintf(line, sizeof(line), "EAPOL %u, handshakes %u", static_cast<unsigned>(heard.eapol),
                  static_cast<unsigned>(heard.handshakes));
    canvas.draw_text(events.x, y, fit_text(line, fonts::ui_sans_bold_22, events.w).c_str(), fonts::ui_sans_bold_22,
                     Gray::Black);
    // Pwnagotchis recognised this session (plan §4.2, Stage 2); they land in the
    // Nearby tool's companion list.
    if (heard.pwn_seen > 0) {
        y += 28;
        std::snprintf(line, sizeof(line), "Pwnagotchis seen %u", static_cast<unsigned>(heard.pwn_seen));
        canvas.draw_text(events.x, y, fit_text(line, fonts::ui_sans_bold_22, events.w).c_str(), fonts::ui_sans_bold_22,
                         Gray::Black);
    }
    y += 14;
    if (heard.notable_count == 0) {
        canvas.draw_wrapped(events.x, y + 26, events.w, 3,
                            running ? "None from any network yet." : "None from any network.", fonts::ui_sans_20,
                            Gray::Black);
        return;
    }
    constexpr int kRowH = 56;
    for (int i = 0; i < heard.notable_count && y + kRowH <= events.bottom(); ++i) {
        const net::NotableNetwork &n = heard.notable[i];
        canvas.fill_rect({events.x, y, events.w, 1}, Gray::Black);
        const bool named = n.ssid[0] != '\0';
        const gfx::Font &font = named ? fonts::ui_sans_bold_22 : fonts::ui_sans_20;
        canvas.draw_text(events.x, y + 24, fit_text(named ? n.ssid : "(no name heard)", font, events.w).c_str(), font,
                         Gray::Black);
        describe(line, sizeof(line), n);
        canvas.draw_text(events.x, y + 48, fit_text(line, fonts::ui_sans_20, events.w).c_str(), fonts::ui_sans_20,
                         Gray::Black);
        if (pick_network) {
            targets.add(kTargetWifiCaptureNet + i, {events.x, y, events.w, kRowH});  // capture just this one
        }
        y += kRowH;
    }
}

}  // namespace

int wifi_rows_for(const Canvas &canvas)
{
    return is_portrait(canvas) ? (footer_y(canvas) - 10 - kPortraitRowTop) / kPortraitRowHeight : kWifiRowsPerPage;
}

int wifi_pages(const WifiView &view)
{
    const int count = view.survey != nullptr ? view.survey->count : 0;
    const int per_page = std::max(1, view.rows_per_page);
    return std::max(1, (count + per_page - 1) / per_page);
}

void draw_wifi_content(Canvas &canvas, const WifiView &view, HitList &targets)
{
    const bool listen = view.listen && view.listening != nullptr;
    add_button(canvas, targets, kTargetWifiNearby, {kLeft, 62, 140, 46}, "Nearby", !view.connection && !listen);
    add_button(canvas, targets, kTargetWifiConnection, {kLeft + 152, 62, 170, 46}, "Connection",
               view.connection && !listen);
    add_button(canvas, targets, kTargetWifiListen, {kLeft + 334, 62, 98, 46}, "Listen", listen);
    if (listen) {
        draw_listen(canvas, view, targets);
    } else if (view.connection) {
        draw_connection(canvas, view, targets);
    } else {
        draw_nearby(canvas, view, targets);
    }
}

}  // namespace pip::ui
