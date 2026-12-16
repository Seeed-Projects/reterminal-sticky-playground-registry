#include "pip/ui/screens.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "pip/gfx/fonts.h"
#include "pip/gfx/picture.h"
#include "pip/state/clock.h"
#include "pip/ui/chrome.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;

struct ToolTile {
    const char *name;
    bool available;
};

constexpr ToolTile kTools[] = {
    {"Notes", false},  {"Reader", false},  {"Images", false},       {"Environment", true},
    {"Focus", true},   {"Journal", true},  {"Sudoku", false},       {"Life counter", false},
    {"Wi-Fi", true},   {"Nearby", true},
};
static_assert(sizeof(kTools) / sizeof(kTools[0]) == kToolCount, "one tile per tool");

constexpr int kButtonTop = 298;
constexpr int kButtonHeight = 64;
constexpr int kRight = 404;  // left edge of the right-hand column

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, {box.x - 6, box.y - 10, box.w + 12, box.h + 20});
}

}  // namespace

void draw_tools_grid(Canvas &canvas, HitList &targets, bool notes_ready, bool sudoku_ready, bool life_ready,
                     bool reader_ready, bool images_ready)
{
    // Four across and three down in landscape (the last row has two).
    // Portrait (plan §3.16) has two wide columns of five, so "Environment"
    // keeps its bold name.
    constexpr int kMargin = 24;
    const bool portrait = is_portrait(canvas);
    const int gap = portrait ? 14 : 16;
    const int columns = portrait ? 2 : 4;
    const int rows = portrait ? 5 : 3;
    const Rect area = content_area(canvas);
    const int tile_w = (canvas.width() - 2 * kMargin - (columns - 1) * gap) / columns;
    const int tile_h = (area.h - 2 * 20 - (rows - 1) * gap) / rows;
    for (int i = 0; i < kToolCount; ++i) {
        const Rect tile = {kMargin + (i % columns) * (tile_w + gap), area.y + 20 + (i / columns) * (tile_h + gap),
                           tile_w, tile_h};
        const ToolTile &tool = kTools[i];
        if (tool.available || (i == kToolNotes && notes_ready) || (i == kToolSudoku && sudoku_ready) ||
            (i == kToolLife && life_ready) || (i == kToolReader && reader_ready) || (i == kToolImages && images_ready)) {
            canvas.stroke_round_rect(tile, 18, 4, Gray::Black);
            draw_text_centered(canvas, tile, tile.y + tile_h / 2 - 2, tool.name, fonts::ui_sans_bold_22, Gray::Black);
            draw_text_centered(canvas, tile, tile.y + tile_h / 2 + 28, "Ready", fonts::ui_sans_20, Gray::Black);
            targets.add(kTargetToolBase + i, tile);
        } else {
            canvas.stroke_round_rect(tile, 18, 2, Gray::Black);
            draw_text_centered(canvas, tile, tile.y + tile_h / 2 - 2, tool.name, fonts::ui_sans_20, Gray::Black);
            draw_text_centered(canvas, tile, tile.y + tile_h / 2 + 28, "Coming soon", fonts::ui_sans_20, Gray::Black);
        }
    }
}

void draw_focus_content(Canvas &canvas, const FocusView &view, HitList &targets)
{
    // Landscape: Pip on the left, the timer on the right. Portrait: Pip
    // above, the timer and its buttons below.
    const bool portrait = is_portrait(canvas);
    const int x = portrait ? 32 : kRight;
    if (portrait) {
        draw_pip(canvas, canvas.width() / 2, kStatusHeight + 168, view.face);
    } else {
        const Rect stage = {0, kStatusHeight, 380, kTabTop - kStatusHeight};
        draw_pip(canvas, stage.x + stage.w / 2, stage.y + 182, view.face);
    }
    const int dy = portrait ? 300 : 0;  // the timer's block moves down below Pip

    const char *label = "Ready to focus";
    switch (view.phase) {
    case focus::Phase::Idle:
        break;
    case focus::Phase::Work:
        label = view.paused ? "Paused" : "Focusing";
        break;
    case focus::Phase::Done:
        label = "Done!";
        break;
    case focus::Phase::Break:
        label = view.paused ? "Break paused" : "On a break";
        break;
    }
    canvas.draw_text(x, 100 + dy, label, fonts::ui_sans_bold_22, Gray::Black);

    char number[8];
    std::snprintf(number, sizeof(number), "%u", static_cast<unsigned>(view.minutes));
    const int digits_w = canvas.draw_text(x, 222 + dy, number, fonts::ui_digits_120, Gray::Black);
    canvas.draw_text(x + digits_w + 12, 222 + dy, view.minutes == 1 ? "minute" : "minutes", fonts::ui_sans_26,
                     Gray::Black);
    canvas.draw_wrapped(x, 262 + dy, canvas.width() - x - 24, portrait ? 2 : 1, view.line, fonts::ui_sans_20,
                        Gray::Black);

    const int y = portrait ? tab_top(canvas) - 28 - kButtonHeight : kButtonTop;
    switch (view.phase) {
    case focus::Phase::Idle:
        add_button(canvas, targets, kTargetFocusLess, {x, y, 72, kButtonHeight}, "–", false);
        add_button(canvas, targets, kTargetFocusMore, {x + 84, y, 72, kButtonHeight}, "+", false);
        add_button(canvas, targets, kTargetFocusStart, {x + 168, y, 204, kButtonHeight}, "Start", true);
        break;
    case focus::Phase::Work:
    case focus::Phase::Break:
        if (view.paused) {
            add_button(canvas, targets, kTargetFocusResume, {x, y, 180, kButtonHeight}, "Resume", true);
        } else {
            add_button(canvas, targets, kTargetFocusPause, {x, y, 180, kButtonHeight}, "Pause", true);
        }
        add_button(canvas, targets, kTargetFocusStop, {x + 196, y, 176, kButtonHeight}, "Stop", false);
        break;
    case focus::Phase::Done:
        add_button(canvas, targets, kTargetFocusBreak, {x, y, 196, kButtonHeight}, "Break 5 min", true);
        add_button(canvas, targets, kTargetFocusFinish, {x + 212, y, 160, kButtonHeight}, "Finish", false);
        break;
    }
}

void draw_message_screen(Canvas &canvas, Expression face, const char *title, const char *body)
{
    canvas.clear(Gray::White);
    if (is_portrait(canvas)) {
        draw_pip(canvas, canvas.width() / 2, 236, face);
        constexpr int kSide = 32;
        canvas.draw_text(kSide, 420, fit_text(title, fonts::ui_sans_bold_40, canvas.width() - 2 * kSide).c_str(),
                         fonts::ui_sans_bold_40, Gray::Black);
        canvas.draw_wrapped(kSide, 472, canvas.width() - 2 * kSide, 8, body, fonts::ui_sans_26, Gray::Black);
        return;
    }
    draw_pip(canvas, 200, 250, face);
    canvas.draw_text(kRight, 160, title, fonts::ui_sans_bold_40, Gray::Black);
    canvas.draw_wrapped(kRight, 212, canvas.width() - kRight - 24, 5, body, fonts::ui_sans_26, Gray::Black);
}

void draw_sleep_screen(Canvas &canvas, const SleepView &view)
{
    canvas.clear(Gray::White);
    const bool portrait = is_portrait(canvas);
    // Portrait (plan §3.16): Pip snoozes above, the words below its quilt.
    const int left = portrait ? 32 : kRight;
    const int text_w = canvas.width() - left - (portrait ? 32 : 24);
    const int top = portrait ? 586 : 160;  // the title's baseline; the rest follows it
    if (portrait) {
        draw_snoozing_pip(canvas, canvas.width() / 2, 236, view.outfit);
    } else {
        draw_snoozing_pip(canvas, 200, 250, view.outfit);
    }
    canvas.draw_text(left, top, view.needs_charge ? "Charge me..." : "Sleeping...", fonts::ui_sans_bold_40,
                     Gray::Black);

    char line[128];
    if (view.needs_charge) {
        // No timer wakes on a nearly empty battery, so no chime either.
        canvas.draw_wrapped(left, top + 52, text_w, 3,
                            "My battery is nearly empty. Plug me in, then press any button to wake me.",
                            fonts::ui_sans_26, Gray::Black);
    } else if (view.counting) {
        const char *what = view.phase == focus::Phase::Break ? "break" : "focus session";
        if (view.minutes_left <= 1) {
            std::snprintf(line, sizeof(line), "Your %s ends within a minute. I'll chime when it's done.", what);
        } else {
            std::snprintf(line, sizeof(line), "Your %s ends in about %u minutes. I'll chime when it's done.", what,
                          static_cast<unsigned>(view.minutes_left));
        }
        const int lines = canvas.draw_wrapped(left, top + 52, text_w, 3, line, fonts::ui_sans_26, Gray::Black);
        canvas.draw_text(left, portrait ? top + 52 + lines * fonts::ui_sans_26.line_height + 6 : 340, "Press any button to wake me.",
                         fonts::ui_sans_20, Gray::Black);
    } else {
        canvas.draw_wrapped(left, top + 52, text_w, 2, "Press any button to wake me.", fonts::ui_sans_26, Gray::Black);
    }
    // The panel keeps this image for hours, so say when it was drawn (plan §3.6).
    if (portrait) {
        // One line at the foot, clear of the words above.
        char since[48] = "";
        char battery[24] = "";
        if (view.since[0] != '\0') {
            std::snprintf(since, sizeof(since), "Asleep since %s", view.since);
        }
        if (view.battery_percent >= 0) {
            std::snprintf(battery, sizeof(battery), "Battery %d%%", view.battery_percent);
        }
        std::snprintf(line, sizeof(line), "%s%s%s", since, since[0] != '\0' && battery[0] != '\0' ? " · " : "",
                      battery);
        canvas.draw_text(left, canvas.height() - 24, line, fonts::ui_sans_20, Gray::Black);
        return;
    }
    if (view.since[0] != '\0') {
        std::snprintf(line, sizeof(line), "Asleep since %s", view.since);
        canvas.draw_text(left, 410, line, fonts::ui_sans_20, Gray::Black);
    }
    if (view.battery_percent >= 0) {
        std::snprintf(line, sizeof(line), "Battery %d%%", view.battery_percent);
        canvas.draw_text(left, 440, line, fonts::ui_sans_20, Gray::Black);
    }
}

namespace {

// Snoozing Pip drawn full size on a page of its own, then shrunk by three.
constexpr int kArtW = 400;
constexpr int kArtH = 420;
constexpr int kShrink = 3;
constexpr int kMiniPipW = kArtW / kShrink;
constexpr int kMiniPipH = kArtH / kShrink;

void draw_mini_snoozing_pip(Canvas &canvas, int x, int y, Outfit outfit)
{
    std::vector<uint8_t> art_bytes(static_cast<size_t>(kArtW) * kArtH / 4);
    Canvas art(kArtW, kArtH, art_bytes.data());
    art.clear(Gray::White);
    draw_snoozing_pip(art, kArtW / 2, 226, outfit);
    gfx::draw_shrunk(canvas, art, {0, 0, kArtW, kArtH}, kShrink, x, y);
}

// The first character of a UTF-8 string.
std::string first_letter(const char *text)
{
    const auto *bytes = reinterpret_cast<const unsigned char *>(text);
    size_t length = 0;
    if (bytes[0] != 0) {
        length = 1;
        while ((bytes[length] & 0xC0) == 0x80 && length < 4) {
            ++length;
        }
    }
    return std::string(text, length);
}

}  // namespace

void draw_plain_cover(Canvas &canvas, const Rect &box, const char *title, const char *author)
{
    const bool small = box.w < 160;
    canvas.fill_rect(box, Gray::White);
    canvas.stroke_rect(box, small ? 2 : 4, Gray::Black);
    const int spine = small ? 7 : 20;
    canvas.fill_rect({box.x + spine, box.y, small ? 2 : 3, box.h}, Gray::Black);
    const Rect face = {box.x + spine + 3, box.y, box.w - spine - 3, box.h};
    if (small) {
        const std::string letter = first_letter(title);
        draw_text_centered(canvas, face, face.y + face.h / 2 + 8, letter.c_str(), fonts::ui_sans_bold_22, Gray::Black);
        return;
    }
    const int text_x = face.x + 18;
    const int text_w = face.w - 36;
    const int lines = canvas.draw_wrapped(text_x, face.y + face.h / 4, text_w, 5, title, fonts::ui_sans_bold_40,
                                          Gray::Black);
    if (author[0] != '\0') {
        canvas.draw_wrapped(text_x, face.y + face.h / 4 + lines * fonts::ui_sans_bold_40.line_height + 24, text_w, 2,
                            author, fonts::ui_sans_26, Gray::Black);
    }
}

void draw_book_sleep(Canvas &canvas, const SleepView &view, const BookSleep &book)
{
    canvas.clear(Gray::White);
    const bool portrait = is_portrait(canvas);
    // Portrait: the cover above, Pip and the words below. Landscape: the
    // cover on the left, the words and Pip on the right.
    const Rect cover_box = portrait ? Rect{(canvas.width() - kBookSleepCoverW) / 2, 24, kBookSleepCoverW, kBookSleepCoverH}
                                    : Rect{24, 24, 320, canvas.height() - 48};
    Rect cover = cover_box;
    if (!book.cover.empty()) {
        cover = gfx::draw_gray(canvas, book.cover, cover_box, gfx::Tones::Four);
    } else {
        const gfx::Size shape = gfx::fit_size(2, 3, cover_box.w, cover_box.h);
        cover = {cover_box.x + (cover_box.w - shape.w) / 2, cover_box.y, shape.w, shape.h};
        draw_plain_cover(canvas, cover, book.title, book.author);
    }

    char read[32] = "";
    if (book.percent >= 0) {
        std::snprintf(read, sizeof(read), "%d%% read", book.percent);
    }
    char since[48];
    if (view.counting) {
        std::snprintf(since, sizeof(since), "%s ends in %u min", view.phase == focus::Phase::Break ? "Break" : "Focus",
                      static_cast<unsigned>(std::max<uint32_t>(view.minutes_left, 1)));
    } else if (view.since[0] != '\0') {
        std::snprintf(since, sizeof(since), "Asleep since %s", view.since);
    } else {
        std::snprintf(since, sizeof(since), "Asleep");
    }
    char battery[24] = "";
    if (view.battery_percent >= 0) {
        std::snprintf(battery, sizeof(battery), "Battery %d%%", view.battery_percent);
    }

    if (portrait) {
        // Pip on the left of the strip below the cover, the words beside it.
        const int top = cover.bottom() + 20;
        draw_mini_snoozing_pip(canvas, 16, top - 6, view.outfit);
        const int x = 16 + kMiniPipW + 12;
        const int w = canvas.width() - x - 20;
        int y = top + fonts::ui_sans_bold_22.ascent;
        y += canvas.draw_wrapped(x, y, w, 2, book.title, fonts::ui_sans_bold_22, Gray::Black) *
             fonts::ui_sans_bold_22.line_height;
        for (const char *line : {static_cast<const char *>(read), static_cast<const char *>(since),
                                 static_cast<const char *>(battery)}) {
            if (line[0] != '\0' && y < canvas.height() - 8) {
                canvas.draw_text(x, y, fit_text(line, fonts::ui_sans_20, w).c_str(), fonts::ui_sans_20, Gray::Black);
                y += fonts::ui_sans_20.line_height;
            }
        }
        return;
    }
    const int x = cover_box.right() + 36;
    const int w = canvas.width() - x - 24;
    int y = 64;
    y += canvas.draw_wrapped(x, y, w, 3, book.title, fonts::ui_sans_bold_40, Gray::Black) *
         fonts::ui_sans_bold_40.line_height;
    if (book.author[0] != '\0') {
        y += 4 + canvas.draw_wrapped(x, y + 4, w, 2, book.author, fonts::ui_sans_26, Gray::Black) *
                     fonts::ui_sans_26.line_height;
    }
    if (read[0] != '\0') {
        canvas.draw_text(x, y + 8, read, fonts::ui_sans_26, Gray::Black);
    }
    const int pip_y = canvas.height() - 24 - kMiniPipH;
    draw_mini_snoozing_pip(canvas, x - 8, pip_y, view.outfit);
    const int words_x = x - 8 + kMiniPipW + 12;
    canvas.draw_text(words_x, pip_y + 64, fit_text(since, fonts::ui_sans_20, canvas.width() - words_x - 16).c_str(),
                     fonts::ui_sans_20, Gray::Black);
    if (battery[0] != '\0') {
        canvas.draw_text(words_x, pip_y + 64 + fonts::ui_sans_20.line_height, battery, fonts::ui_sans_20, Gray::Black);
    }
}

void draw_sleep_badge(Canvas &canvas, const SleepView &view)
{

    char first[64];
    char second[32] = "";
    if (view.counting) {
        std::snprintf(first, sizeof(first), "%s ends in %u min", view.phase == focus::Phase::Break ? "Break" : "Focus",
                      static_cast<unsigned>(std::max<uint32_t>(view.minutes_left, 1)));
    } else if (view.since[0] != '\0') {
        std::snprintf(first, sizeof(first), "Asleep since %s", view.since);
    } else {
        std::snprintf(first, sizeof(first), "Asleep");
    }
    if (view.battery_percent >= 0) {
        std::snprintf(second, sizeof(second), "Battery %d%%", view.battery_percent);
    }
    const int mini_w = kMiniPipW;
    const int mini_h = kMiniPipH;
    const int w = std::max({mini_w, gfx::text_width(fonts::ui_sans_20, first), gfx::text_width(fonts::ui_sans_20, second)}) + 32;
    const int h = mini_h + 16 + (second[0] != '\0' ? 2 : 1) * fonts::ui_sans_20.line_height + 12;
    const Rect box = {canvas.width() - 16 - w, canvas.height() - 16 - h, w, h};
    canvas.fill_round_rect(box, 18, Gray::White);
    canvas.stroke_round_rect(box, 18, 3, Gray::Black);
    draw_mini_snoozing_pip(canvas, box.x + (w - mini_w) / 2, box.y + 6, view.outfit);
    const int text_y = box.y + 6 + mini_h + 4 + fonts::ui_sans_20.ascent;
    draw_text_centered(canvas, box, text_y, first, fonts::ui_sans_20, Gray::Black);
    if (second[0] != '\0') {
        draw_text_centered(canvas, box, text_y + fonts::ui_sans_20.line_height, second, fonts::ui_sans_20, Gray::Black);
    }
}

}  // namespace pip::ui
