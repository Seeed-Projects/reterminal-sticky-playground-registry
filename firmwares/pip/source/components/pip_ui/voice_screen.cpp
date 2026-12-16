#include "pip/ui/voice_screen.h"

#include <algorithm>
#include <cstdio>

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
constexpr int kRowsTop = 150;
constexpr int kRowHeight = 46;  // far enough apart that the Delete buttons' targets don't overlap
constexpr int kPortraitRowHeight = 70;  // portrait: when, then the excerpt below it
constexpr int kExcerptX = 300;
constexpr int kOpenButtonsTop = 326;  // clear of the tab bar's padded targets
constexpr int kOpenButtonH = 56;
constexpr size_t kLongText = 170;     // past this, a smaller font fits more of it

// The page's right edge and, for an open note, where its last row of buttons
// goes: landscape keeps one row at 326; portrait sits above the tab bar.
int right_of(const Canvas &canvas)
{
    return canvas.width() - kLeft;
}
int buttons_top(const Canvas &canvas)
{
    return is_portrait(canvas) ? tab_top(canvas) - 24 - kOpenButtonH : kOpenButtonsTop;
}

void add_button(Canvas &canvas, HitList &targets, int id, const Rect &box, const char *label, bool filled)
{
    draw_button(canvas, box, label, filled);
    targets.add(id, {box.x - 4, box.y - 4, box.w + 8, box.h + 8});
}

// "Today 9:14 pm", "Nov 5, 21:14", or "Time unknown".
void describe_time(const VoiceView &view, int64_t at, char *out, size_t size)
{
    static constexpr const char *kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                              "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (at <= 0) {
        std::snprintf(out, size, "Time unknown");
        return;
    }
    const state::CivilTime local = state::to_local(view.zone, at);
    char clock[16];
    state::format_clock(local, view.twelve_hour, clock, sizeof(clock));
    if (view.now > 0) {
        const state::CivilTime today = state::to_local(view.zone, view.now);
        if (today.year == local.year && today.month == local.month && today.day == local.day) {
            std::snprintf(out, size, "Today %s", clock);
            return;
        }
    }
    std::snprintf(out, size, "%s %d, %s", kMonths[local.month - 1], local.day, clock);
}

// The summary under the title: what waits, and why.
void draw_summary(Canvas &canvas, const VoiceView &view, int waiting, HitList &targets)
{
    const int edge = right_of(canvas);
    char line[120];
    int width = edge - kLeft;
    if (waiting == 0) {
        std::snprintf(line, sizeof(line), "Tap a note to read it. The phone page plays and downloads them.");
    } else if (!view.service) {
        std::snprintf(line, sizeof(line), "%d waiting for text: add your transcription bridge on Pip's setup page.",
                      waiting);
    } else if (view.sending) {
        std::snprintf(line, sizeof(line), "%s", view.service_line[0] != '\0' ? view.service_line : "Sending...");
    } else {
        if (view.service_line[0] != '\0') {
            std::snprintf(line, sizeof(line), "%s", view.service_line);
        } else {
            std::snprintf(line, sizeof(line), "%d waiting for text.", waiting);
        }
        const Rect send = {edge - 160, 104, 160, 40};
        add_button(canvas, targets, kTargetVoiceSend, send, "Send now", false);
        width = send.x - 16 - kLeft;
    }
    canvas.draw_text(kLeft, 136, fit_text(line, fonts::ui_sans_20, width).c_str(), fonts::ui_sans_20, Gray::Black);
}

// What a note asks for, to confirm: its text, the list (Other list changes
// it), the items to tick, then Add, Save as note and Delete.
void draw_suggestion(Canvas &canvas, const VoiceView &view, const voice::Note &note, HitList &targets)
{
    const voice::Suggestion &suggestion = *view.suggestion;
    const std::vector<bool> &chosen = *view.chosen;
    const int edge = right_of(canvas);
    const bool portrait = is_portrait(canvas);
    // Portrait has room for more of the text, and for chips in more rows.
    const int text_lines = portrait ? 4 : 2;
    const int dy = (text_lines - 2) * fonts::ui_sans_20.line_height;
    canvas.draw_wrapped(kLeft, 136, edge - kLeft, text_lines, note.text.c_str(), fonts::ui_sans_20, Gray::Black);
    char line[96];
    std::snprintf(line, sizeof(line), suggestion.new_list ? "Add to a new list, %s:" : "Add to %s:",
                  suggestion.list.c_str());
    const Rect other = {edge - 170, 170 + dy, 170, 40};
    canvas.draw_text(kLeft, 198 + dy, fit_text(line, fonts::ui_sans_bold_22, other.x - 16 - kLeft).c_str(),
                     fonts::ui_sans_bold_22, Gray::Black);
    add_button(canvas, targets, kTargetVoiceList, other, "Other list", false);
    // The items as chips, ticked ones filled, in rows 50 px apart: two in
    // landscape, five in portrait.
    const int chip_rows = portrait ? 5 : 2;
    int x = kLeft;
    int row = 0;
    for (size_t i = 0; i < suggestion.items.size() && i < static_cast<size_t>(kVoiceChips); ++i) {
        const std::string label = fit_text(suggestion.items[i], fonts::ui_sans_bold_22, 260);
        const int width = gfx::text_width(fonts::ui_sans_bold_22, label.c_str()) + 32;
        if (x + width > edge) {
            if (++row == chip_rows) {
                break;
            }
            x = kLeft;
        }
        add_button(canvas, targets, kTargetVoiceItem + static_cast<int>(i), {x, 220 + dy + row * 50, width, 40},
                   label.c_str(), i < chosen.size() && chosen[i]);
        x += width + 12;
    }
    // Landscape: Add, Save as note and Delete in one row. Portrait: Add and
    // Save as note, then Delete below them.
    const int bottom = buttons_top(canvas);
    const int top = portrait ? bottom - kOpenButtonH - 28 : bottom;
    const int half = (edge - kLeft - 16) / 2;
    const int ticked = static_cast<int>(std::count(chosen.begin(), chosen.end(), true));
    if (ticked > 0) {
        std::snprintf(line, sizeof(line), "Add %d item%s", ticked, ticked == 1 ? "" : "s");
        add_button(canvas, targets, kTargetVoiceAddItems, {kLeft, top, portrait ? half : 220, kOpenButtonH}, line,
                   true);
    }
    const int save_x = portrait ? kLeft + half + 16 : kLeft + 236;
    if (note.noted) {
        canvas.draw_text(save_x, top + 36, "In Notes", fonts::ui_sans_bold_22, Gray::Black);
    } else {
        add_button(canvas, targets, kTargetVoiceSaveNote, {save_x, top, portrait ? half : 200, kOpenButtonH},
                   "Save as note", false);
    }
    add_button(canvas, targets, kTargetVoiceDeleteOpen, {edge - 160, bottom, 160, kOpenButtonH}, "Delete", false);
}

// One note, whole: when, how long, its text, what became of it, and its buttons.
void draw_open_note(Canvas &canvas, const VoiceView &view, const voice::Note &note, HitList &targets)
{
    const int edge = right_of(canvas);
    const bool portrait = is_portrait(canvas);
    char when[40];
    describe_time(view, note.created_at, when, sizeof(when));
    const unsigned seconds = (note.duration_ms + 500) / 1000;
    char line[96];
    std::snprintf(line, sizeof(line), "%s \xC2\xB7 %u:%02u", when, seconds / 60, seconds % 60);
    // Portrait's 432 px may not hold it at 40 px: then the smaller bold.
    const bool fits = gfx::text_width(fonts::ui_sans_bold_40, line) <= edge - kLeft;
    canvas.draw_text(kLeft, fits ? 100 : 92, line, fits ? fonts::ui_sans_bold_40 : fonts::ui_sans_bold_22,
                     Gray::Black);
    const int buttons = buttons_top(canvas);
    if (!note.has_text) {
        canvas.draw_wrapped(kLeft, 160, edge - kLeft, portrait ? 5 : 3,
                            view.service ? "Waiting for its text. Pip sends it to your transcription bridge the next "
                                           "time it's online."
                                         : "Waiting for its text. Add your transcription bridge on Pip's setup page.",
                            fonts::ui_sans_26, Gray::Black);
        if (view.service && !view.sending) {
            add_button(canvas, targets, kTargetVoiceSend, {kLeft, buttons, 200, 56}, "Send now", true);
        }
        add_button(canvas, targets, kTargetVoiceDeleteOpen, {edge - 160, buttons, 160, 56}, "Delete", false);
        return;
    }
    if (view.suggestion != nullptr && view.chosen != nullptr && !view.suggestion->items.empty() &&
        note.added_to.empty()) {
        draw_suggestion(canvas, view, note, targets);
        return;
    }
    // Four lines of the larger font, or six of the smaller (portrait: eleven
    // or sixteen); the phone page has the rest.
    const bool long_text = note.text.size() > kLongText;
    const int text_lines = portrait ? (long_text ? 16 : 11) : (long_text ? 6 : 4);
    canvas.draw_wrapped(kLeft, 158, edge - kLeft, text_lines,
                        note.text.empty() ? "(No words heard in this one.)" : note.text.c_str(),
                        long_text ? fonts::ui_sans_20 : fonts::ui_sans_26, Gray::Black);
    const Rect remove = {edge - 160, buttons, 160, 56};
    int right = remove.x - 16;
    if (view.can_undo) {
        // Portrait puts Undo above Delete, leaving the row's left for the status.
        const Rect undo = portrait ? Rect{edge - 160, buttons - 56 - 28, 160, 56} : Rect{right - 120, buttons, 120, 56};
        add_button(canvas, targets, kTargetVoiceUndo, undo, "Undo", false);
        if (!portrait) {
            right = undo.x - 16;
        }
    }
    std::string status;
    if (!note.added_to.empty()) {
        status = "Added to " + note.added_to;
    }
    if (note.noted) {
        status += status.empty() ? "Saved in Notes" : " \xC2\xB7 in Notes";
    }
    if (status.empty() && !note.text.empty()) {
        add_button(canvas, targets, kTargetVoiceSaveNote, {kLeft, buttons, portrait ? 230 : 240, 56}, "Save as note",
                   true);
    } else if (!status.empty()) {
        canvas.draw_text(kLeft, buttons + 36, fit_text(status, fonts::ui_sans_bold_22, right - kLeft).c_str(),
                         fonts::ui_sans_bold_22, Gray::Black);
    }
    add_button(canvas, targets, kTargetVoiceDeleteOpen, remove, "Delete", false);
}

}  // namespace

int voice_rows_for(const Canvas &canvas)
{
    // Landscape's five; portrait's taller rows down to the tab bar.
    return is_portrait(canvas) ? std::min(kVoiceMaxRows, (tab_top(canvas) - 16 - kRowsTop) / kPortraitRowHeight)
                               : kVoiceRowsPerPage;
}

int voice_pages(const VoiceView &view)
{
    const int count = view.notes != nullptr ? static_cast<int>(view.notes->size()) : 0;
    const int per_page = std::max(1, view.rows_per_page);
    return std::max(1, (count + per_page - 1) / per_page);
}

void draw_voice_content(Canvas &canvas, const VoiceView &view, HitList &targets)
{
    const std::vector<voice::Note> &notes = *view.notes;
    const int edge = right_of(canvas);
    const bool portrait = is_portrait(canvas);
    const int per_page = std::max(1, view.rows_per_page);
    const bool reading = view.confirm < 0 && view.card && view.open >= 0 && view.open < static_cast<int>(notes.size());
    if (reading) {
        draw_open_note(canvas, view, notes[view.open], targets);
        return;
    }
    canvas.draw_text(kLeft, 100, "Voice notes", fonts::ui_sans_bold_40, Gray::Black);
    char line[96];
    if (view.confirm >= 0 && view.confirm < static_cast<int>(notes.size())) {
        char when[40];
        describe_time(view, notes[view.confirm].created_at, when, sizeof(when));
        std::snprintf(line, sizeof(line), "Delete the voice note from %s?", when);
        canvas.draw_wrapped(kLeft, 170, edge - kLeft, portrait ? 3 : 2, line, fonts::ui_sans_26, Gray::Black);
        add_button(canvas, targets, kTargetVoiceYes, {kLeft, portrait ? 270 : 240, 200, 60}, "Delete", true);
        add_button(canvas, targets, kTargetVoiceNo, {kLeft + 216, portrait ? 270 : 240, 200, 60}, "Keep", false);
        return;
    }
    if (!view.card) {
        canvas.draw_wrapped(kLeft, 160, edge - kLeft, 3, "Voice notes live on the microSD card. Put one in to record.",
                            fonts::ui_sans_26, Gray::Black);
        return;
    }
    if (notes.empty()) {
        canvas.draw_wrapped(kLeft, 160, edge - kLeft, 3,
                            "None yet. Hold OK, or tap Quick note on Companion, and talk.", fonts::ui_sans_26,
                            Gray::Black);
        return;
    }
    draw_summary(canvas, view, voice::waiting(notes), targets);

    const int pages = voice_pages(view);
    const int page = std::clamp(view.page, 0, pages - 1);
    if (pages > 1) {
        const Rect up = {edge - 136, 64, 64, 46};
        const Rect down = {edge - 64, 64, 64, 46};
        if (page > 0) {
            add_button(canvas, targets, kTargetVoiceUp, up, "↑", false);
        }
        if (page < pages - 1) {
            add_button(canvas, targets, kTargetVoiceDown, down, "↓", false);
        }
        std::snprintf(line, sizeof(line), "%d/%d", page + 1, pages);
        canvas.draw_text(up.x - 12 - gfx::text_width(fonts::ui_sans_20, line), 94, line, fonts::ui_sans_20,
                         Gray::Black);
    }
    const int delete_x = edge - 120;
    for (int row = 0; row < per_page; ++row) {
        const int i = page * per_page + row;
        if (i >= static_cast<int>(notes.size())) {
            break;
        }
        if (portrait) {
            // When and how long on the first line, the start of its text below.
            const int top = kRowsTop + row * kPortraitRowHeight;
            canvas.fill_rect({kLeft, top, edge - kLeft, 1}, Gray::Black);
            char when[40];
            describe_time(view, notes[i].created_at, when, sizeof(when));
            const unsigned seconds = (notes[i].duration_ms + 500) / 1000;
            std::snprintf(line, sizeof(line), "%s \xC2\xB7 %u:%02u", when, seconds / 60, seconds % 60);
            canvas.draw_text(kLeft, top + 30, fit_text(line, fonts::ui_sans_bold_22, delete_x - 16 - kLeft).c_str(),
                             fonts::ui_sans_bold_22, Gray::Black);
            const char *excerpt = !notes[i].has_text      ? "Waiting for text"
                                  : notes[i].text.empty() ? "(No words heard)"
                                                          : notes[i].text.c_str();
            canvas.draw_text(kLeft, top + 58, fit_text(excerpt, fonts::ui_sans_20, delete_x - 16 - kLeft).c_str(),
                             fonts::ui_sans_20, Gray::Black);
            targets.add(kTargetVoiceOpen + row, {kLeft, top + 2, delete_x - 12 - kLeft, kPortraitRowHeight - 4});
            add_button(canvas, targets, kTargetVoiceDelete + row, {delete_x, top + 16, 120, 38}, "Delete", false);
            continue;
        }
        const int top = kRowsTop + row * kRowHeight;
        canvas.fill_rect({kLeft, top, edge - kLeft, 1}, Gray::Black);
        char when[40];
        describe_time(view, notes[i].created_at, when, sizeof(when));
        canvas.draw_text(kLeft, top + 32, when, fonts::ui_sans_bold_22, Gray::Black);
        const unsigned seconds = (notes[i].duration_ms + 500) / 1000;
        std::snprintf(line, sizeof(line), "%u:%02u", seconds / 60, seconds % 60);
        canvas.draw_text(kExcerptX - 16 - gfx::text_width(fonts::ui_sans_20, line), top + 32, line, fonts::ui_sans_20,
                         Gray::Black);
        const char *excerpt = !notes[i].has_text      ? "Waiting for text"
                              : notes[i].text.empty() ? "(No words heard)"
                                                      : notes[i].text.c_str();
        const std::string fitted = fit_text(excerpt, fonts::ui_sans_20, delete_x - 16 - kExcerptX);
        canvas.draw_text(kExcerptX, top + 32, fitted.c_str(), fonts::ui_sans_20, Gray::Black);
        // The row reads its note; kept clear of the Delete button's padded target.
        targets.add(kTargetVoiceOpen + row, {kLeft, top + 2, delete_x - 12 - kLeft, kRowHeight - 4});
        add_button(canvas, targets, kTargetVoiceDelete + row, {delete_x, top + 5, 120, 38}, "Delete", false);
    }
}

}  // namespace pip::ui
