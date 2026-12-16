#include "pip/ui/journal_screen.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "pip/gfx/font.h"
#include "pip/gfx/fonts.h"
#include "pip/ui/chrome.h"

namespace pip::ui {
namespace {

using gfx::Canvas;
using gfx::Gray;
using gfx::Rect;
namespace fonts = gfx::fonts;

constexpr int kLeft = 24;
constexpr int kRowsTop = 172;          // landscape; portrait's summary takes two lines more
constexpr int kPortraitRowsTop = 220;
constexpr int kRowHeight = 37;
constexpr const char *kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
constexpr const char *kWeekdays[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
constexpr const char *kLevels[] = {"Easy", "Medium", "Hard"};

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label)
{
    draw_button(canvas, box, label, false);
    targets.add(id, {box.x - 4, box.y - 4, box.w + 8, box.h + 8});
}

int64_t day_number(const state::CivilTime &time)
{
    return state::to_epoch({time.year, time.month, time.day, 0, 0, 0}) / 86400;
}

void heading_for(const JournalView &view, const state::CivilTime &local, char *out, size_t size)
{
    const int64_t day = day_number(local);
    if (view.now > 0) {
        const int64_t today = day_number(state::to_local(view.zone, view.now));
        if (day == today) {
            std::snprintf(out, size, "Today");
            return;
        }
        if (day == today - 1) {
            std::snprintf(out, size, "Yesterday");
            return;
        }
    }
    std::snprintf(out, size, "%s, %s %d", kWeekdays[((day + 4) % 7 + 7) % 7], kMonths[local.month - 1], local.day);
}

int rows_top(const Canvas &canvas)
{
    return is_portrait(canvas) ? kPortraitRowsTop : kRowsTop;
}

}  // namespace

void describe_event(const state::Event &event, char *out, size_t size)
{
    // int32_t is long on the ESP32 and int on the PC: format plain ints.
    const int value = static_cast<int>(event.value);
    const int extra = static_cast<int>(event.extra);
    switch (event.kind) {
    case state::EventKind::Hatched:
        std::snprintf(out, size, "Pip hatched. Hello!");
        return;
    case state::EventKind::FocusDone:
        std::snprintf(out, size, "Focused for %d minute%s.", value, value == 1 ? "" : "s");
        return;
    case state::EventKind::SudokuSolved:
        std::snprintf(out, size, "Solved a%s %s Sudoku in %d minute%s.", value == 0 ? "n" : "",
                      kLevels[std::clamp(value, 0, 2)], extra, extra == 1 ? "" : "s");
        return;
    case state::EventKind::NetworksMet:
        if (value == 1) {
            std::snprintf(out, size, "Met a new Wi-Fi network.");
        } else {
            std::snprintf(out, size, "Met %d new Wi-Fi networks.", value);
        }
        return;
    case state::EventKind::VoiceNote:
        if (value < 60) {
            std::snprintf(out, size, "Recorded a %d-second voice note.", value);
        } else {
            std::snprintf(out, size, "Recorded a %d:%02d voice note.", value / 60, value % 60);
        }
        return;
    case state::EventKind::MetPip:
        if (value <= 1) {
            std::snprintf(out, size, "Met another Pip!");
        } else {
            std::snprintf(out, size, "Met another Pip (%d in all).", value);
        }
        return;
    case state::EventKind::MetPwnagotchi:
        if (value <= 1) {
            std::snprintf(out, size, "Met a Pwnagotchi in the wild!");
        } else {
            std::snprintf(out, size, "Met %d Pwnagotchis in the wild!", value);
        }
        return;
    }
    out[0] = '\0';
}

std::vector<JournalRow> journal_rows(const JournalView &view)
{
    std::vector<JournalRow> rows;
    if (view.voice_waiting > 0) {
        JournalRow row;
        std::snprintf(row.time, sizeof(row.time), "Now");
        std::snprintf(row.text, sizeof(row.text), "%d voice note%s waiting for transcription.", view.voice_waiting,
                      view.voice_waiting == 1 ? "" : "s");
        rows.push_back(row);
    }
    if (view.journal == nullptr) {
        return rows;
    }
    // Newest first by time; the order kept breaks ties, and unknown times go last.
    std::vector<const state::Event *> events;
    for (auto it = view.journal->events.rbegin(); it != view.journal->events.rend(); ++it) {
        events.push_back(&*it);
    }
    std::stable_sort(events.begin(), events.end(), [](const state::Event *a, const state::Event *b) {
        if ((a->at > 0) != (b->at > 0)) {
            return a->at > 0;
        }
        return a->at > b->at;
    });
    // A heading never ends a page: one that would goes to the next page.
    const size_t per_page = static_cast<size_t>(std::max(2, view.rows_per_page));
    const auto add_heading = [&rows, per_page](const JournalRow &heading) {
        if (rows.size() % per_page == per_page - 1) {
            rows.push_back(JournalRow());
        }
        rows.push_back(heading);
    };
    int64_t shown_day = INT64_MIN;
    for (const state::Event *event : events) {
        JournalRow row;
        if (event->at > 0) {
            const state::CivilTime local = state::to_local(view.zone, event->at);
            const int64_t day = day_number(local);
            if (day != shown_day) {
                JournalRow heading;
                heading.heading = true;
                heading_for(view, local, heading.text, sizeof(heading.text));
                add_heading(heading);
                shown_day = day;
            }
            state::format_clock(local, view.twelve_hour, row.time, sizeof(row.time));
        } else if (shown_day != INT64_MAX) {
            JournalRow heading;
            heading.heading = true;
            std::snprintf(heading.text, sizeof(heading.text), "Time unknown");
            add_heading(heading);
            shown_day = INT64_MAX;
        }
        describe_event(*event, row.text, sizeof(row.text));
        rows.push_back(row);
    }
    return rows;
}

int journal_rows_for(const Canvas &canvas)
{
    return (tab_top(canvas) - rows_top(canvas)) / kRowHeight;  // 6 in landscape, 13 in portrait
}

int journal_pages(const JournalView &view)
{
    const int count = static_cast<int>(journal_rows(view).size());
    const int per_page = std::max(2, view.rows_per_page);
    return std::max(1, (count + per_page - 1) / per_page);
}

void draw_journal_content(Canvas &canvas, const JournalView &view, HitList &targets)
{
    const state::PetState &pet = *view.pet;
    const int right = canvas.width() - 24;
    const int per_page = std::max(2, view.rows_per_page);
    const bool portrait = is_portrait(canvas);
    const int top = rows_top(canvas);
    canvas.draw_text(kLeft, 100, "Journal", fonts::ui_sans_bold_40, Gray::Black);

    // The time together, then what's been done.
    char line[160];
    char since[40];
    if (pet.hatched_at > 0) {
        const state::CivilTime hatched = state::to_local(view.zone, pet.hatched_at);
        std::snprintf(since, sizeof(since), "%s %d, %d", kMonths[hatched.month - 1], hatched.day, hatched.year);
    } else {
        std::snprintf(since, sizeof(since), "before the clock was set");
    }
    std::snprintf(line, sizeof(line), "Together since %s, %u visit%s, %u tickle%s", since,
                  static_cast<unsigned>(pet.boots), pet.boots == 1 ? "" : "s", static_cast<unsigned>(pet.tickles),
                  pet.tickles == 1 ? "" : "s");
    // Portrait has room for each to take two lines.
    const int summary_lines = portrait ? 2 : 1;
    const int second = 134 + summary_lines * fonts::ui_sans_20.line_height;
    if (portrait) {
        canvas.draw_wrapped(kLeft, 134, right - kLeft, 2, line, fonts::ui_sans_20, Gray::Black);
    } else {
        canvas.draw_text(kLeft, 134, fit_text(line, fonts::ui_sans_20, right - kLeft).c_str(), fonts::ui_sans_20,
                         Gray::Black);
    }
    std::snprintf(line, sizeof(line), "Focus %u session%s (%u min), %d Sudoku solved, %u network%s met",
                  static_cast<unsigned>(pet.focus_sessions), pet.focus_sessions == 1 ? "" : "s",
                  static_cast<unsigned>(pet.focus_minutes), view.sudoku_solved,
                  static_cast<unsigned>(pet.networks_met), pet.networks_met == 1 ? "" : "s");
    if (portrait) {
        canvas.draw_wrapped(kLeft, second, right - kLeft, 2, line, fonts::ui_sans_20, Gray::Black);
    } else {
        canvas.draw_text(kLeft, second, fit_text(line, fonts::ui_sans_20, right - kLeft).c_str(), fonts::ui_sans_20,
                         Gray::Black);
    }

    const std::vector<JournalRow> rows = journal_rows(view);
    if (rows.empty()) {
        canvas.draw_wrapped(kLeft, top + 40, right - kLeft, 4,
                            "Nothing yet. Focus sessions, Sudoku wins, networks met and voice notes show up here.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }
    const int pages = std::max(1, (static_cast<int>(rows.size()) + per_page - 1) / per_page);
    const int page = std::clamp(view.page, 0, pages - 1);
    if (pages > 1) {
        const Rect up = {right - 136, 64, 64, 46};
        const Rect down = {right - 64, 64, 64, 46};
        if (page > 0) {
            add_button(canvas, targets, kTargetJournalUp, up, "↑");
        }
        if (page < pages - 1) {
            add_button(canvas, targets, kTargetJournalDown, down, "↓");
        }
        std::snprintf(line, sizeof(line), "%d/%d", page + 1, pages);
        canvas.draw_text(up.x - 12 - gfx::text_width(fonts::ui_sans_20, line), 94, line, fonts::ui_sans_20,
                         Gray::Black);
    }
    canvas.fill_rect({kLeft, top - 6, right - kLeft, 2}, Gray::Black);
    for (int i = 0; i < per_page; ++i) {
        const int index = page * per_page + i;
        if (index >= static_cast<int>(rows.size())) {
            break;
        }
        const JournalRow &row = rows[index];
        const int baseline = top + i * kRowHeight + 27;
        if (row.heading) {
            canvas.draw_text(kLeft, baseline, row.text, fonts::ui_sans_bold_22, Gray::Black);
        } else {
            canvas.draw_text(kLeft + 16, baseline, row.time, fonts::ui_sans_20, Gray::Black);
            // Portrait's narrower column takes a long event in the smaller type before cutting it.
            const int text_x = portrait ? 134 : 150;
            const int room = right - text_x;
            const bool smaller = portrait && gfx::text_width(fonts::ui_sans_26, row.text) > room;
            const gfx::Font &font = smaller ? fonts::ui_sans_20 : fonts::ui_sans_26;
            canvas.draw_text(text_x, baseline, fit_text(row.text, font, room).c_str(), font, Gray::Black);
        }
    }
}

}  // namespace pip::ui
