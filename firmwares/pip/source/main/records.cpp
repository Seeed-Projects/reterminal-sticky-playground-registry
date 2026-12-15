// Saving and loading Pip's records on userdata: Pip, the focus timer, notes, Sudoku, the life
// counter, the screen and the Journal.
#include "app.h"

namespace app {

bool save_notes(const char *reason)
{
    std::string json;
    uint32_t seq = 0;
    {
        BookLock lock;
        json = pip::notes::to_json(s_book);
        seq = s_book.seq;
    }
    const int64_t start = esp_timer_get_time();
    const esp_err_t result = pip::storage::write_atomic(kNotesRecord, json);
    ESP_LOGI(kTag, "saved notes seq=%" PRIu32 " (%s, %u bytes) in %" PRId64 " ms: %s", seq, reason,
             static_cast<unsigned>(json.size()), (esp_timer_get_time() - start) / 1000, esp_err_to_name(result));
    if (result == ESP_OK) {
        s_notes_unsaved = false;
    }
    return result == ESP_OK;
}

void load_notes()
{
    BookLock lock;
    const int used = pip::notes::load_newest(pip::storage::read_copies(kNotesRecord), s_book);
    if (used >= 0) {
        ESP_LOGI(kTag, "loaded notes seq=%" PRIu32 ": %u entries", s_book.seq,
                 static_cast<unsigned>(s_book.entries.size()));
    }
}

bool save_sudoku(const char *reason)
{
    ++s_sudoku.seq;
    const esp_err_t result = pip::storage::write_atomic(kSudokuRecord, pip::sudoku::to_json(s_sudoku));
    ESP_LOGI(kTag, "saved sudoku seq=%" PRIu32 " (%s): %s", s_sudoku.seq, reason, esp_err_to_name(result));
    if (result == ESP_OK) {
        s_sudoku_unsaved = false;
    }
    return result == ESP_OK;
}

bool save_life(const char *reason)
{
    ++s_life.seq;
    const esp_err_t result = pip::storage::write_atomic(kLifeRecord, pip::state::to_json(s_life));
    ESP_LOGI(kTag, "saved life seq=%" PRIu32 " (%s): %s", s_life.seq, reason, esp_err_to_name(result));
    if (result == ESP_OK) {
        s_life_unsaved = false;
    }
    return result == ESP_OK;
}

// How Pip is held (plan §3.16).
void load_screen(pip::ui::Shell &shell)
{
    pip::state::ScreenPrefs prefs;
    if (pip::state::load_newest(pip::storage::read_copies(kScreenRecord), prefs) >= 0) {
        ESP_LOGI(kTag, "loaded the screen seq=%" PRIu32 ": %s%s", prefs.seq, prefs.portrait ? "portrait" : "landscape",
                 prefs.turned ? ", turned around" : "");
        shell.set_screen(prefs);
    } else {
        // Nothing saved yet (a new Pip): upright, like Seeed's own firmware.
        ESP_LOGI(kTag, "no screen saved yet: upright");
        shell.set_screen(pip::state::fresh_screen());
    }
}

void save_screen(pip::ui::Shell &shell)
{
    pip::state::ScreenPrefs prefs = shell.screen();
    prefs.seq += 1;
    const esp_err_t result = pip::storage::write_atomic(kScreenRecord, pip::state::to_json(prefs));
    ESP_LOGI(kTag, "saved the screen seq=%" PRIu32 ": %s%s: %s", prefs.seq, prefs.portrait ? "portrait" : "landscape",
             prefs.turned ? ", turned around" : "", esp_err_to_name(result));
    if (result == ESP_OK) {
        shell.set_screen(prefs);  // keeps the seq
    }
}

void load_life()
{
    if (pip::state::load_newest(pip::storage::read_copies(kLifeRecord), s_life) >= 0) {
        ESP_LOGI(kTag, "loaded life seq=%" PRIu32 ": %s", s_life.seq, s_life.active ? "a game on" : "no game");
    }
}

void load_sudoku()
{
    if (pip::sudoku::load_newest(pip::storage::read_copies(kSudokuRecord), s_sudoku) >= 0) {
        ESP_LOGI(kTag, "loaded sudoku seq=%" PRIu32 ": %s", s_sudoku.seq,
                 s_sudoku.active && !s_sudoku.solved ? "a puzzle in progress" : "no puzzle on the board");
    }
}

void save_journal()
{
    if (!s_journal_ok) {
        return;
    }
    ++s_journal.seq;
    const esp_err_t result = pip::storage::write_atomic(kJournalRecord, pip::state::to_json(s_journal));
    ESP_LOGI(kTag, "saved the journal seq=%" PRIu32 " (%u events): %s", s_journal.seq,
             static_cast<unsigned>(s_journal.events.size()), esp_err_to_name(result));
}

void load_journal()
{
    if (pip::state::load_newest(pip::storage::read_copies(kJournalRecord), s_journal) >= 0) {
        ESP_LOGI(kTag, "loaded the journal seq=%" PRIu32 ": %u events", s_journal.seq,
                 static_cast<unsigned>(s_journal.events.size()));
    }
    // Pip's first day starts the timeline, for a Pip that hatched before the journal.
    if (!pip::state::has_event(s_journal, pip::state::EventKind::Hatched) && s_pet.hatched_at > 0) {
        pip::state::add_event(s_journal, {s_pet.hatched_at, pip::state::EventKind::Hatched, 0, 0});
        save_journal();
    }
}

// The shell's own events (focus, Sudoku, the Wi-Fi tool) into the Journal,
// saved in one write.
void save_shell_events(pip::ui::Shell &shell)
{
    static std::vector<pip::state::Event> events;  // not on the main stack
    if (shell.take_events(events)) {
        for (const pip::state::Event &event : events) {
            pip::state::add_event(s_journal, event);
        }
        save_journal();
        shell.journal_updated();
    }
}

void add_event(pip::ui::Shell &shell, const pip::state::Event &event)
{
    pip::state::add_event(s_journal, event);
    save_journal();
    shell.journal_updated();
}

bool save_focus()
{
    if (!s_wall_valid) {
        return false;  // a session timed on the monotonic clock can't survive a reboot
    }
    ++s_focus_seq;
    const esp_err_t result = pip::storage::write_atomic(kFocusRecord, s_timer.to_json(s_focus_seq));
    ESP_LOGI(kTag, "saved focus seq=%" PRIu32 " phase=%d: %s", s_focus_seq, static_cast<int>(s_timer.phase()),
             esp_err_to_name(result));
    return result == ESP_OK;
}

void load_focus()
{
    if (!s_wall_valid) {
        return;
    }
    const int used = pip::focus::load_newest(pip::storage::read_copies(kFocusRecord), s_timer, s_focus_seq);
    if (used >= 0) {
        ESP_LOGI(kTag, "loaded focus seq=%" PRIu32 ": phase=%d paused=%d, %" PRIu32 " s left", s_focus_seq,
                 static_cast<int>(s_timer.phase()), s_timer.paused(), s_timer.remaining_s(wall_now()));
    }
}

void play_holiday_tune(pip::pet::Occasion occasion)
{
    const pip::pet::Note *notes = nullptr;
    const size_t count = pip::pet::occasion_tune(occasion, &notes);
    ESP_LOGI(kTag, "holiday tune for %s: %u notes", pip::pet::occasion_name(occasion), static_cast<unsigned>(count));
    // The buzzer takes patterns of 8 and queues two behind the one playing.
    for (size_t first = 0; first < count; first += 8) {
        bsp::Tone tones[8];
        const size_t n = std::min<size_t>(8, count - first);
        for (size_t i = 0; i < n; ++i) {
            tones[i] = {notes[first + i].hz, notes[first + i].ms};
        }
        bsp::buzzer_play(tones, n);
    }
}

bool save_pet(const char *reason)
{
    ++s_pet.seq;
    if (s_wall_valid) {
        s_pet.last_seen = wall_now();
    }
    const int64_t start = esp_timer_get_time();
    const esp_err_t result = pip::storage::write_atomic(kPetRecord, pip::state::to_json(s_pet));
    ESP_LOGI(kTag, "saved pet seq=%" PRIu32 " (%s) in %" PRId64 " ms: %s", s_pet.seq, reason,
             (esp_timer_get_time() - start) / 1000, esp_err_to_name(result));
    return result == ESP_OK;
}

void load_pet()
{
    constexpr const char *kCopyNames[] = {"pet.json", "pet.json.tmp", "pet.json.bak"};
    const std::vector<std::string> copies = pip::storage::read_copies(kPetRecord);
    const int used = pip::state::load_newest(copies, s_pet);
#ifdef PIP_DISCHARGE_TEST
    s_pet_copy = used;
    s_pet_loaded_seq = used >= 0 ? s_pet.seq : 0;
#endif
    if (used >= 0) {
        ESP_LOGI(kTag, "loaded pet from %s: seq=%" PRIu32 " boots=%" PRIu32 " tickles=%" PRIu32, kCopyNames[used],
                 s_pet.seq, s_pet.boots, s_pet.tickles);
    } else {
        ESP_LOGW(kTag, "no valid saved pet (copies %u/%u/%u bytes); starting fresh",
                 static_cast<unsigned>(copies[0].size()), static_cast<unsigned>(copies[1].size()),
                 static_cast<unsigned>(copies[2].size()));
    }
}

}  // namespace app
