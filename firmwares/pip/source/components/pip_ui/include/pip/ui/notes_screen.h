#pragma once

#include <cstdint>

#include "pip/gfx/canvas.h"
#include "pip/notes/notes.h"
#include "pip/ui/chrome.h"
#include "pip/ui/hit.h"
#include "pip/ui/refresh.h"

namespace pip::ui {

inline constexpr int kTargetNotesRowBase = 500;  // + the row on the page
inline constexpr int kTargetNotesUp = 520;
inline constexpr int kTargetNotesDown = 521;
inline constexpr int kTargetNotesPhone = 522;  // open the phone page
inline constexpr int kTargetNotesPhoneStop = 523;
inline constexpr int kTargetNotesClear = 524;  // clear ticked items (asks first)
inline constexpr int kTargetNotesClearYes = 525;
inline constexpr int kTargetNotesClearNo = 526;
inline constexpr int kTargetNotesVoice = 527;  // the voice notes

// The Notes tool: the index of lists and notes (newest first), a list with
// tick boxes, or a note's text, each in pages. Text arrives from the phone
// page (and from voice later); on the device, items are ticked off and
// ticked items cleared (plan §3.12: no on-device keyboard yet).
class NotesScreen {
public:
    enum class Request : uint8_t { None, OpenPortal, ClosePortal, OpenVoice };

    static constexpr int kRowHeight = 52;

    explicit NotesScreen(notes::Book &book) : book_(book) {}

    void reset();  // the index, first page
    // Up one level. False at the index, where the shell leaves the tool.
    bool back();
    // A tap or OK on one of this screen's targets; returns the redraw needed.
    RefreshHint activate(int target, int64_t now);
    // The book changed elsewhere (the phone page): keeps the view valid.
    RefreshHint book_changed();
    void render(gfx::Canvas &canvas, const PortalView &portal, HitList &targets);
    const char *back_label() const;  // the status strip's back button
    bool take_changed();             // the device changed the book; the caller saves it
    Request take_request();
    void set_voice_count(int count) { voice_count_ = count; }  // a Voice button when there are any

private:
    enum class View : uint8_t { Index, List, Note };

    const notes::Entry *open_entry() const;
    int rows_per_page(const PortalView &portal) const;
    int item_count() const;  // entries, items or text lines in the current view
    void render_index(gfx::Canvas &canvas, const PortalView &portal, HitList &targets, int first_row);
    void render_list(gfx::Canvas &canvas, const notes::Entry &list, HitList &targets);
    void render_note(gfx::Canvas &canvas, const notes::Entry &note, HitList &targets);
    // The ↑ ↓ page buttons: in the header in landscape, in the footer row
    // (footer_y()) in portrait.
    void add_pager(gfx::Canvas &canvas, HitList &targets, int pages, int right, int y);
    int footer_y() const;  // portrait's row of buttons above the tab bar
    int rows_between(int first_row) const;

    notes::Book &book_;
    View view_ = View::Index;
    uint32_t entry_id_ = 0;
    int page_ = 0;
    int index_page_ = 0;  // where the index was, for coming back
    int rows_ = 5;        // rows on the last rendered page (for row targets)
    int line_count_ = 0;  // a note's wrapped lines, as last rendered
    // The shape last drawn (plan §3.16): the content's right edge, the
    // bottom of the content, and a note's lines a page.
    bool portrait_ = false;
    int right_ = 776;
    int bottom_ = 404;
    int note_lines_ = 7;
    bool confirm_clear_ = false;
    bool changed_ = false;
    Request request_ = Request::None;
    int voice_count_ = 0;
};

}  // namespace pip::ui
