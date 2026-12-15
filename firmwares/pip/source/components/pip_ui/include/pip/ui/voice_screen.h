#pragma once

#include <cstdint>
#include <vector>

#include "pip/gfx/canvas.h"
#include "pip/state/zone.h"
#include "pip/ui/hit.h"
#include "pip/voice/extract.h"
#include "pip/voice/voice.h"

namespace pip::ui {

inline constexpr int kTargetVoiceOpen = 930;    // + row on the page (up to kVoiceMaxRows): read its text
inline constexpr int kTargetVoiceSaveNote = 945;
inline constexpr int kTargetVoiceSend = 946;    // send the waiting notes now
inline constexpr int kTargetVoiceDeleteOpen = 947;
inline constexpr int kTargetVoiceAddItems = 948;
inline constexpr int kTargetVoiceUndo = 949;
inline constexpr int kTargetVoiceList = 950;   // another list for the items
inline constexpr int kTargetVoiceItem = 951;   // + the item: tick or untick it
inline constexpr int kVoiceChips = 9;          // items shown to tick; the rest are added as they are
inline constexpr int kTargetVoiceDelete = 960;  // + row on the page (asks first)
inline constexpr int kTargetVoiceUp = 970;
inline constexpr int kTargetVoiceDown = 971;
inline constexpr int kTargetVoiceYes = 972;
inline constexpr int kTargetVoiceNo = 973;

inline constexpr int kVoiceRowsPerPage = 5;  // in landscape; portrait fits more (voice_rows_for())
inline constexpr int kVoiceMaxRows = 10;     // room for the row targets (930 and 960 up)

struct VoiceView {
    const std::vector<voice::Note> *notes = nullptr;
    int page = 0;
    int open = -1;     // the note (index) being read; -1 for the list
    int confirm = -1;  // the note (index) a Delete is asking about; -1 for none
    bool card = true;  // a microSD card is in
    bool service = false;   // a transcription service is set
    bool sending = false;   // the network service is sending notes now
    const char *service_line = "";  // the last attempt's outcome
    // For the open note: what it asks for (no items: nothing), which of the
    // items are ticked, and whether its last add can be undone.
    const voice::Suggestion *suggestion = nullptr;
    const std::vector<bool> *chosen = nullptr;
    bool can_undo = false;
    state::Zone zone;
    bool twelve_hour = false;
    int64_t now = 0;  // 0 when the clock is unknown
    int rows_per_page = kVoiceRowsPerPage;  // voice_rows_for() the canvas it goes on
};

// How many notes a page of the list holds on this canvas.
int voice_rows_for(const gfx::Canvas &canvas);
int voice_pages(const VoiceView &view);
// The voice notes (plan §4.1): when each was recorded, how long it is and
// the start of its text, newest first, with Delete. Tapping one shows its
// whole text, with Save as note, and when it asks for items on a list
// ("add milk to the shopping list"), a card to tick them and add them, with
// Undo after. Notes without text wait for the transcription service; the
// phone page plays and downloads them.
void draw_voice_content(gfx::Canvas &canvas, const VoiceView &view, HitList &targets);

}  // namespace pip::ui
