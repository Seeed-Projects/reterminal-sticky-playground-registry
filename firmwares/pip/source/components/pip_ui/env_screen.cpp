#include "pip/ui/env_screen.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "pip/gfx/fonts.h"
#include "pip/state/clock.h"
#include "pip/ui/chrome.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Point;
using gfx::Rect;
namespace fonts = gfx::fonts;

constexpr int kLeft = 24;
constexpr int kOutside = 412;  // the right-hand column (landscape)
constexpr int kBottomRow = 334;
constexpr int kPortraitShift = 262;  // portrait: the outside block sits under the indoor one

constexpr const char *kWeekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, {box.x - 4, box.y - 6, box.w + 8, box.h + 12});
}

const char *unit_symbol(env::Units units)
{
    return units == env::Units::Fahrenheit ? "°F" : "°C";
}

void draw_indoor(Canvas &canvas, const EnvView &view, HitList &targets)
{
    canvas.draw_text(kLeft, 92, "Indoor", fonts::ui_sans_bold_22, Gray::Black);
    if (view.history != nullptr) {
        add_button(canvas, targets, kTargetEnvHistory, {252, 64, 128, 40}, "Past day", false);
    }
    const env::Indoor &indoor = *view.indoor;
    if (!indoor.valid) {
        canvas.draw_wrapped(kLeft, 150, 340, 2, "No reading from the sensor yet.", fonts::ui_sans_26, Gray::Black);
        return;
    }
    // Whole degrees: steadier on e-paper, and the panel redraws less.
    char number[16];
    std::snprintf(number, sizeof(number), "%ld", std::lround(env::to_units(indoor.celsius, view.units)));
    const int width = canvas.draw_text(kLeft - 4, 212, number, fonts::ui_digits_120, Gray::Black);
    canvas.draw_text(kLeft + width + 4, 150, unit_symbol(view.units), fonts::ui_sans_bold_40, Gray::Black);

    std::snprintf(number, sizeof(number), "%ld%%", std::lround(indoor.humidity));
    const int humidity_w = canvas.draw_text(kLeft, 268, number, fonts::ui_sans_bold_40, Gray::Black);
    canvas.draw_text(kLeft + humidity_w + 10, 268, "humidity", fonts::ui_sans_26, Gray::Black);
    canvas.draw_text(kLeft, 306, env::comfort(indoor), fonts::ui_sans_26, Gray::Black);
}

std::string temperature(float value)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%ld°", std::lround(value));
    return text;
}

// The weather block at (x0, +dy): landscape's right column, or portrait's
// lower half.
void draw_outside(Canvas &canvas, const EnvView &view, int x0, int dy)
{
    const int right = canvas.width() - kLeft;
    const int title_w = canvas.draw_text(x0, 92 + dy, "Outside", fonts::ui_sans_bold_22, Gray::Black);
    if (view.place[0] != '\0') {
        const std::string place = fit_text(view.place, fonts::ui_sans_20, right - x0 - title_w - 12);
        canvas.draw_text(x0 + title_w + 12, 92 + dy, place.c_str(), fonts::ui_sans_20, Gray::Black);
    }
    const env::Weather &weather = *view.weather;
    if (view.place[0] == '\0') {
        canvas.draw_wrapped(x0, 140 + dy, right - x0, 4,
                            view.wifi_saved ? "Choose a place on the phone page to see its weather here."
                                            : "Set up Wi-Fi in Settings, then choose a place for the weather.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }
    if (!weather.valid) {
        canvas.draw_wrapped(x0, 140 + dy, right - x0, 3,
                            view.updating ? "Fetching the weather..." : "No weather yet. Tap Refresh.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }
    const std::string now = temperature(weather.temperature);
    const int now_w = canvas.draw_text(x0, 150 + dy, now.c_str(), fonts::ui_sans_bold_40, Gray::Black);
    const std::string description =
        fit_text(env::describe(weather.code), fonts::ui_sans_26, right - x0 - now_w - 14);
    canvas.draw_text(x0 + now_w + 14, 150 + dy, description.c_str(), fonts::ui_sans_26, Gray::Black);

    char line[96];
    const char *wind_unit = weather.units == env::Units::Fahrenheit ? "mph" : "km/h";
    if (weather.humidity >= 0) {
        std::snprintf(line, sizeof(line), "Humidity %d%%, wind %ld %s", weather.humidity, std::lround(weather.wind),
                      wind_unit);
    } else {
        std::snprintf(line, sizeof(line), "Wind %ld %s", std::lround(weather.wind), wind_unit);
    }
    canvas.draw_text(x0, 182 + dy, line, fonts::ui_sans_20, Gray::Black);

    for (int i = 0; i < weather.day_count; ++i) {
        const env::Day &day = weather.days[i];
        const int y = 216 + dy + i * 28;
        const char *label = "Today";
        if (i > 0) {
            const int64_t days = state::to_epoch({day.year, day.month, day.day, 0, 0, 0}) / 86400;
            label = kWeekdays[((days + 4) % 7 + 7) % 7];  // 1970-01-01 was a Thursday
        }
        canvas.draw_text(x0, y, label, fonts::ui_sans_bold_22, Gray::Black);
        const std::string range = temperature(day.max) + " / " + temperature(day.min);
        canvas.draw_text(x0 + 84, y, range.c_str(), fonts::ui_sans_20, Gray::Black);
        std::string summary = env::describe(day.code);
        if (day.rain_chance >= 30) {
            summary = std::to_string(day.rain_chance) + "% rain";
        }
        summary = fit_text(summary, fonts::ui_sans_20, right - (x0 + 196));
        canvas.draw_text(x0 + 196, y, summary.c_str(), fonts::ui_sans_20, Gray::Black);
    }

    // When it was fetched, in Pip's local time.
    char time[16];
    state::format_clock(state::to_local(view.zone, weather.as_of), view.twelve_hour, time, sizeof(time));
    const int64_t age = view.now > 0 ? view.now - weather.as_of : 0;
    if (age >= 2 * 3600) {
        std::snprintf(line, sizeof(line), "As of %s, %ld hours ago", time, static_cast<long>(age / 3600));
    } else {
        std::snprintf(line, sizeof(line), "As of %s", time);
    }
    canvas.draw_text(x0, 300 + dy, line, fonts::ui_sans_20, Gray::Black);
}


// --- The past day ---------------------------------------------------------------

constexpr int kSlots = env::History::kSlots;

// Where the past day's charts go: wide and low in landscape, taller in portrait.
struct Charts {
    explicit Charts(const Canvas &canvas)
    {
        if (is_portrait(canvas)) {
            temp = {84, 168, canvas.width() - 84 - 24, 270};
            humidity = {84, 494, temp.w, 110};
            hours = 640;
        }
    }
    Rect temp = {100, 116, 660, 136};
    Rect humidity = {100, 292, 660, 52};
    int hours = 374;  // the hour labels' baseline
};

void dotted_h(Canvas &canvas, int x0, int x1, int y)
{
    for (int x = x0; x <= x1; x += 4) {
        canvas.set_pixel(x, y, Gray::Black);
    }
}

void dotted_v(Canvas &canvas, int x, int y0, int y1)
{
    for (int y = y0; y <= y1; y += 4) {
        canvas.set_pixel(x, y, Gray::Black);
    }
}

// Whole steps around [low, high], at least `span` apart.
void axis_range(float low, float high, float step, float span, float &bottom, float &top)
{
    bottom = std::floor(low / step) * step;
    top = std::ceil(high / step) * step;
    if (top - bottom < span) {
        bottom = std::floor(((low + high) / 2 - span / 2) / step) * step;
        top = bottom + span;
    }
}

// One line per run of readings; a lone reading is a dot.
void draw_series(Canvas &canvas, const Rect &plot, const float *values, const bool *present, float bottom, float top,
                 int thickness)
{
    Point previous;
    bool joined = false;
    for (int i = 0; i < kSlots; ++i) {
        if (!present[i]) {
            joined = false;
            continue;
        }
        const Point point = {plot.x + i * plot.w / (kSlots - 1),
                             plot.bottom() - static_cast<int>(std::lround((values[i] - bottom) / (top - bottom) * plot.h))};
        if (joined) {
            canvas.line(previous, point, thickness, Gray::Black);
        } else if (i + 1 >= kSlots || !present[i + 1]) {
            canvas.fill_circle(point.x, point.y, thickness, Gray::Black);
        }
        previous = point;
        joined = true;
    }
}

void axis_label(Canvas &canvas, int plot_x, int baseline, float value, const char *suffix)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%ld%s", std::lround(value), suffix);
    const int width = gfx::text_width(fonts::ui_sans_20, text);
    canvas.draw_text(plot_x - 10 - width, baseline, text, fonts::ui_sans_20, Gray::Black);
}

void draw_history(Canvas &canvas, const EnvView &view)
{
    const int right = canvas.width() - kLeft;
    const bool portrait = is_portrait(canvas);
    const Charts charts(canvas);
    const Rect &temp_plot = charts.temp;
    const Rect &humidity_plot = charts.humidity;
    const int title_w = canvas.draw_text(kLeft, 92, "Indoor, past day", fonts::ui_sans_bold_22, Gray::Black);
    if (view.now <= 0) {
        canvas.draw_wrapped(kLeft, 150, right - kLeft, portrait ? 5 : 3,
                            "Pip needs to know the time to keep a history. Set up Wi-Fi in Settings so the clock "
                            "syncs.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }
    const int64_t last = env::slot_of(view.now);
    const int64_t first = last - kSlots + 1;
    float temps[kSlots];
    float humidities[kSlots];
    bool present[kSlots];
    int count = 0;
    int coldest = -1;
    int warmest = -1;
    for (int i = 0; i < kSlots; ++i) {
        env::Indoor reading;
        present[i] = env::reading_at(*view.history, first + i, reading);
        if (!present[i]) {
            continue;
        }
        temps[i] = env::to_units(reading.celsius, view.units);
        humidities[i] = reading.humidity;
        coldest = coldest < 0 || temps[i] < temps[coldest] ? i : coldest;
        warmest = warmest < 0 || temps[i] >= temps[warmest] ? i : warmest;
        ++count;
    }
    if (count == 0) {
        canvas.draw_wrapped(kLeft, 150, right - kLeft, portrait ? 5 : 3,
                            "No readings yet. Pip takes one every half hour, even while it sleeps.", fonts::ui_sans_26,
                            Gray::Black);
        return;
    }

    char low_at[16];
    char high_at[16];
    const int64_t slot_s = env::History::kSlotS;
    state::format_clock(state::to_local(view.zone, (first + coldest) * slot_s), view.twelve_hour, low_at,
                        sizeof(low_at));
    state::format_clock(state::to_local(view.zone, (first + warmest) * slot_s), view.twelve_hour, high_at,
                        sizeof(high_at));
    char line[96];
    std::snprintf(line, sizeof(line), "Low %.1f° at %s, high %.1f° at %s", temps[coldest], low_at, temps[warmest],
                  high_at);
    if (portrait) {
        // Under the title: two lines of it fit.
        canvas.draw_wrapped(kLeft, 124, right - kLeft, 2, line, fonts::ui_sans_20, Gray::Black);
    } else {
        const std::string summary = fit_text(line, fonts::ui_sans_20, right - (kLeft + title_w + 20));
        canvas.draw_text(kLeft + title_w + 20, 92, summary.c_str(), fonts::ui_sans_20, Gray::Black);
    }

    float low = temps[coldest];
    float high = temps[warmest];
    float humidity_low = 100;
    float humidity_high = 0;
    for (int i = 0; i < kSlots; ++i) {
        if (present[i]) {
            humidity_low = std::min(humidity_low, humidities[i]);
            humidity_high = std::max(humidity_high, humidities[i]);
        }
    }
    float bottom = 0;
    float top = 0;
    axis_range(low, high, 1, 2, bottom, top);
    float humidity_bottom = 0;
    float humidity_top = 0;
    axis_range(humidity_low, humidity_high, 5, 10, humidity_bottom, humidity_top);

    for (const Rect &plot : {temp_plot, humidity_plot}) {
        dotted_h(canvas, plot.x, plot.right(), plot.y);
        dotted_h(canvas, plot.x, plot.right(), plot.bottom());
    }
    axis_label(canvas, temp_plot.x, temp_plot.y + 7, top, "°");
    axis_label(canvas, temp_plot.x, temp_plot.bottom() + 7, bottom, "°");
    axis_label(canvas, temp_plot.x, humidity_plot.y + 7, humidity_top, "%");
    axis_label(canvas, temp_plot.x, humidity_plot.bottom() + 7, humidity_bottom, "%");

    // Every six hours of local time, a dotted line and its hour. Real offsets
    // are whole quarter hours, so 15-minute steps find each mark.
    const int64_t from = first * slot_s;
    const int64_t span = (kSlots - 1) * slot_s;
    int last_label_right = 0;
    for (int64_t t = from; t <= from + span; t += 15 * 60) {
        const state::CivilTime local = state::to_local(view.zone, t);
        if (local.minute != 0 || local.hour % 6 != 0) {
            continue;
        }
        const int x = temp_plot.x + static_cast<int>((t - from) * temp_plot.w / span);
        dotted_v(canvas, x, temp_plot.y, temp_plot.bottom());
        dotted_v(canvas, x, humidity_plot.y, humidity_plot.bottom());
        char hour[16];
        state::format_hour(local.hour, view.twelve_hour, hour, sizeof(hour));
        const int width = gfx::text_width(fonts::ui_sans_20, hour);
        const int left = std::clamp(x - width / 2, 0, canvas.width() - 4 - width);
        canvas.draw_text(left, charts.hours, hour, fonts::ui_sans_20, Gray::Black);
        last_label_right = left + width;
    }
    const int now_w = gfx::text_width(fonts::ui_sans_20, "now");
    if (last_label_right < temp_plot.right() - now_w - 12) {
        canvas.draw_text(std::min(temp_plot.right() - now_w / 2, canvas.width() - 4 - now_w), charts.hours, "now",
                         fonts::ui_sans_20, Gray::Black);
    }

    draw_series(canvas, temp_plot, temps, present, bottom, top, 3);
    draw_series(canvas, humidity_plot, humidities, present, humidity_bottom, humidity_top, 2);
}

}  // namespace

void draw_env_content(Canvas &canvas, const EnvView &view, HitList &targets)
{
    if (view.show_history && view.history != nullptr) {
        draw_history(canvas, view);
        return;
    }
    // Landscape: indoor and outside side by side. Portrait: indoor above,
    // outside below, the buttons above the tab bar.
    const bool portrait = is_portrait(canvas);
    const int right = canvas.width() - kLeft;
    const int outside_x = portrait ? kLeft : kOutside;
    const int dy = portrait ? kPortraitShift : 0;
    const int bottom_row = portrait ? tab_top(canvas) - 24 - 56 : kBottomRow;
    draw_indoor(canvas, view, targets);
    if (portrait) {
        canvas.fill_rect({kLeft, 326, right - kLeft, 2}, Gray::Black);
    } else {
        canvas.fill_rect({392, 66, 2, 252}, Gray::Black);
    }
    draw_outside(canvas, view, outside_x, dy);
    canvas.draw_text(outside_x, 324 + (portrait ? dy + 2 : 0), "Data: Open-Meteo.com, CC BY 4.0", fonts::ui_sans_20,
                     Gray::Black);

    if (view.phone_open || view.phone_joining) {
        char line[96];
        const Rect stop = {right - 120, bottom_row, 120, 56};
        const int text_top = portrait ? bottom_row - 36 : 356;
        if (view.phone_open) {
            std::snprintf(line, sizeof(line), "Phone page: http://pip.local or http://%s", view.address);
            const int lines = canvas.draw_wrapped(kLeft, text_top, (portrait ? stop.x - 16 : right) - kLeft,
                                                  portrait ? 3 : 1, line, fonts::ui_sans_20, Gray::Black);
            std::snprintf(line, sizeof(line), "PIN %s", view.pin);
            canvas.draw_text(kLeft, text_top + lines * fonts::ui_sans_20.line_height + 4, line, fonts::ui_sans_bold_22,
                             Gray::Black);
        } else {
            canvas.draw_wrapped(kLeft, text_top + 14, (portrait ? stop.x - 16 : right) - kLeft, 2,
                                "Joining your Wi-Fi for the phone page...", fonts::ui_sans_20, Gray::Black);
        }
        add_button(canvas, targets, kTargetEnvPhoneStop, stop, "Stop", false);
        return;
    }
    if (!view.wifi_saved) {
        return;
    }
    int place_x = kLeft;
    if (view.place[0] != '\0') {
        place_x = kLeft + 180;
        if (view.updating) {
            draw_button(canvas, {kLeft, bottom_row, 168, 56}, "Updating...", false);  // no target while it runs
        } else {
            add_button(canvas, targets, kTargetEnvRefresh, {kLeft, bottom_row, 168, 56}, "Refresh", false);
        }
    }
    add_button(canvas, targets, kTargetEnvPlace, {place_x, bottom_row, 200, 56},
               view.place[0] != '\0' ? "Change place" : "Choose place", view.place[0] == '\0');
    if (view.problem[0] != '\0' && !view.updating) {
        const std::string problem = fit_text(view.problem, fonts::ui_sans_20, right - outside_x);
        canvas.draw_text(outside_x, portrait ? bottom_row - 14 : 370, problem.c_str(), fonts::ui_sans_20, Gray::Black);
    }
}

}  // namespace pip::ui
