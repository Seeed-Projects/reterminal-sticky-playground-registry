// Voice notes (plan §4.1): the card, recording, transcripts, the phone page's and the network
// service's hooks, and keeping.
#include "app.h"

namespace app {

void load_voice_settings()
{
    if (pip::voice::load_newest(pip::storage::read_copies(kVoiceRecord), s_voice_settings) >= 0) {
        ESP_LOGI(kTag, "loaded voice settings seq=%" PRIu32 ": keep %d day(s)", s_voice_settings.seq,
                 s_voice_settings.keep_days);
    }
}

void save_voice_settings()
{
    ++s_voice_settings.seq;
    const esp_err_t result = pip::storage::write_atomic(kVoiceRecord, pip::voice::to_json(s_voice_settings));
    ESP_LOGI(kTag, "saved voice settings seq=%" PRIu32 ": %s", s_voice_settings.seq, esp_err_to_name(result));
}

bool ensure_card()
{
    if (!s_card && bsp::sd_card_present() && bsp::sd_mount() == ESP_OK) {
        mkdir("/sdcard/pip", 0775);
        mkdir(pip::voice::kDir, 0775);
        s_card = true;
        pip::reader::card_ready();
        pip::pictures::card_ready();
    }
    return s_card;
}

std::string voice_path(const std::string &name)
{
    return std::string(pip::voice::kDir) + "/" + name;
}

// A note's transcript beside it (v123.json for v123.wav).
bool read_transcript(const std::string &name, pip::voice::Transcript &out)
{
    FILE *file = std::fopen(voice_path(pip::voice::transcript_name(name)).c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    std::string json(16 * 1024, '\0');
    json.resize(std::fread(json.data(), 1, json.size(), file));
    std::fclose(file);
    return pip::voice::from_json(json, out);
}

// Written whole beside the note, then renamed into place.
bool write_transcript(const std::string &name, const pip::voice::Transcript &transcript)
{
    const std::string path = voice_path(pip::voice::transcript_name(name));
    const std::string temporary = path.substr(0, path.size() - 5) + ".tmp";
    const std::string json = pip::voice::to_json(transcript);
    FILE *file = std::fopen(temporary.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    bool ok = std::fwrite(json.data(), 1, json.size(), file) == json.size();
    ok = std::fflush(file) == 0 && fsync(fileno(file)) == 0 && ok;
    ok = std::fclose(file) == 0 && ok;
    unlink(path.c_str());  // FAT won't rename over a file
    ok = ok && std::rename(temporary.c_str(), path.c_str()) == 0;
    if (!ok) {
        unlink(temporary.c_str());
    }
    return ok;
}

std::vector<pip::voice::Note> list_voice_notes()
{
    std::vector<pip::voice::Note> notes;
    std::string recording;
    {
        VoiceLock lock;
        recording = s_recording_name;
    }
    DIR *dir = s_card ? opendir(pip::voice::kDir) : nullptr;
    if (dir == nullptr) {
        return notes;
    }
    while (const dirent *entry = readdir(dir)) {
        int64_t epoch = 0;
        struct stat info = {};
        const std::string name = entry->d_name;
        if (name != recording && pip::voice::parse_name(name, epoch) && stat(voice_path(name).c_str(), &info) == 0) {
            pip::voice::Note note;
            note.name = name;
            note.created_at = epoch;
            note.duration_ms = pip::voice::duration_ms(pip::voice::data_bytes(info.st_size));
            pip::voice::Transcript transcript;
            if (read_transcript(name, transcript)) {
                note.has_text = true;
                note.text = std::move(transcript.text);
                note.noted = transcript.noted;
                note.added_to = std::move(transcript.added_to);
                note.accepted_at = transcript.accepted_at;
            }
            notes.push_back(std::move(note));
        }
    }
    closedir(dir);
    pip::voice::sort_newest_first(notes);
    return notes;
}

void refresh_voice(pip::ui::Shell &shell)
{
    shell.set_voice_notes(list_voice_notes(), s_card);
}

// A reset in the middle of a recording leaves its header sizes at 0.
void repair_voice_notes()
{
    int repaired = 0;
    for (const pip::voice::Note &note : list_voice_notes()) {
        repaired += pip::voice::repair(voice_path(note.name).c_str()) ? 1 : 0;
    }
    if (repaired > 0) {
        ESP_LOGW(kTag, "voice: repaired %d recording%s cut off by a reset", repaired, repaired == 1 ? "" : "s");
    }
}

void start_voice(pip::ui::Shell &shell)
{
    if (pip::voice::recorder_running()) {
        return;
    }
    if (!ensure_card()) {
        shell.voice_stopped(false, "I need a microSD card to keep voice notes.", now_ms());
        return;
    }
    // Named by when it was recorded; never over an existing note.
    int64_t epoch = wall_now();
    std::string name;
    struct stat info = {};
    do {
        name = pip::voice::file_name(epoch > 0 ? epoch++ : 0, s_unnamed++);
    } while (stat(voice_path(name).c_str(), &info) == 0);
    {
        VoiceLock lock;
        s_recording_name = name;
    }
    if (!pip::voice::recorder_start(voice_path(name).c_str())) {
        {
            VoiceLock lock;
            s_recording_name.clear();
        }
        shell.voice_stopped(false, "My microphone didn't start. Try again?", now_ms());
        return;
    }
    ESP_LOGI(kTag, "voice: recording");
    shell.voice_started(now_ms());
}

void stop_voice(pip::ui::Shell &shell)
{
    if (!pip::voice::recorder_running()) {
        return;
    }
    const uint32_t bytes = pip::voice::recorder_stop();
    const uint32_t ms = pip::voice::duration_ms(bytes);
    std::string name;
    {
        VoiceLock lock;
        name.swap(s_recording_name);
    }
    char line[64];
    bool saved = false;
    if (bytes == 0) {
        std::snprintf(line, sizeof(line), "Something went wrong saving that. Is the card full?");
    } else if (ms < pip::voice::kMinMs) {
        unlink(voice_path(name).c_str());
        std::snprintf(line, sizeof(line), "That was too short to keep.");
    } else {
        const unsigned seconds = (ms + 500) / 1000;
        if (seconds < 60) {
            std::snprintf(line, sizeof(line), "Saved a %u-second voice note.", seconds);
        } else {
            std::snprintf(line, sizeof(line), "Saved a %u:%02u voice note.", seconds / 60, seconds % 60);
        }
        saved = true;
        add_event(shell, {wall_now(), pip::state::EventKind::VoiceNote, static_cast<int32_t>(seconds), 0});
    }
    ESP_LOGI(kTag, "voice: %u ms recorded, %s", static_cast<unsigned>(ms), saved ? "kept" : "not kept");
    shell.voice_stopped(saved, line, now_ms());
    refresh_voice(shell);
    if (saved) {
        request_transcription();
    }
}

bool delete_voice(const std::string &name)
{
    int64_t epoch = 0;
    {
        VoiceLock lock;
        if (!s_card || !pip::voice::parse_name(name, epoch) || name == s_recording_name || name == s_claimed_name) {
            return false;
        }
    }
    const bool deleted = unlink(voice_path(name).c_str()) == 0;
    unlink(voice_path(pip::voice::transcript_name(name)).c_str());
    ESP_LOGI(kTag, "voice: a note deleted: %s", deleted ? "yes" : "no");
    return deleted;
}

// Recordings kept long enough since their text was used (plan §4.1): with
// Keep set to 30 or 7 days, a note saved as a note or added to a list loses
// its recording (and transcript file) that long after; its text stays where
// it was put. Notes used before this existed get dated now, so nothing goes
// sooner than chosen. Waiting and unused notes are never touched. Counts only.
void expire_voice_notes(pip::ui::Shell &shell)
{
    const int keep = s_voice_settings.keep_days;
    if (keep <= 0 || !s_card || !s_wall_valid) {
        return;
    }
    const int64_t now = wall_now();
    int removed = 0;
    int dated = 0;
    for (const pip::voice::Note &note : list_voice_notes()) {
        if (!note.has_text || (!note.noted && note.added_to.empty())) {
            continue;
        }
        if (note.accepted_at <= 0) {
            pip::voice::Transcript transcript;
            if (read_transcript(note.name, transcript)) {
                transcript.accepted_at = now;
                dated += write_transcript(note.name, transcript) ? 1 : 0;
            }
            continue;
        }
        if (pip::voice::expired(note, keep, now) && delete_voice(note.name)) {
            ++removed;
        }
    }
    if (removed > 0 || dated > 0) {
        ESP_LOGI(kTag, "voice: %d recording(s) past %d days removed, %d dated for keeping", removed, keep, dated);
        refresh_voice(shell);
    }
}

// A transcribed note's text into Notes, as a new note. The main loop picks
// up the change and saves the book; the note is marked as noted.
bool voice_to_note(const std::string &name)
{
    int64_t epoch = 0;
    pip::voice::Transcript transcript;
    if (!s_card || !pip::voice::parse_name(name, epoch) || !read_transcript(name, transcript) ||
        transcript.text.empty()) {
        return false;
    }
    pip::notes::Edit edit;
    edit.op = pip::notes::Op::AddNote;
    edit.title = pip::voice::note_title(transcript.text, 40);
    edit.text = transcript.text;
    {
        BookLock lock(pdMS_TO_TICKS(kNotesWebWaitMs));
        if (!lock.held || !pip::notes::apply(s_book, edit, wall_now())) {
            return false;
        }
    }
    s_notes_edited_on_web = true;  // the main loop saves the book and redraws
    transcript.noted = true;
    if (transcript.accepted_at == 0 && s_wall_valid) {
        transcript.accepted_at = wall_now();  // the keeping clock starts (plan §4.1)
    }
    write_transcript(name, transcript);
    s_voice_changed = true;
    ESP_LOGI(kTag, "voice: a note's text saved into Notes");
    return true;
}

bool same_title(const std::string &a, const std::string &b)
{
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

// A transcribed note's items onto a list in Notes: the list with that title
// (in any case), or a new one. Items already open on it are left out. The
// add is remembered for undo_voice_add(), and the note marked with the list.
// `line` gets what Pip says; logs count items and never name them.
bool voice_add_items(const std::string &name, const std::string &title, const std::vector<std::string> &items,
                     std::string &line)
{
    int64_t epoch = 0;
    pip::voice::Transcript transcript;
    if (!s_card || !pip::voice::parse_name(name, epoch) || !read_transcript(name, transcript) || items.empty()) {
        line = "I couldn't find that voice note.";
        return false;
    }
    std::string list_title;
    uint32_t added = 0;
    bool made_list = false;
    {
        BookLock lock(pdMS_TO_TICKS(kNotesWebWaitMs));
        if (!lock.held) {
            line = "My notes are busy. Try again in a moment.";
            return false;
        }
        const pip::notes::Entry *list = nullptr;
        for (const pip::notes::Entry &entry : s_book.entries) {
            if (entry.kind == pip::notes::Kind::List && same_title(entry.title, title)) {
                list = &entry;
                break;
            }
        }
        uint32_t created = 0;
        if (list == nullptr) {
            pip::notes::Edit make;
            make.op = pip::notes::Op::AddList;
            make.title = title;
            if (!pip::notes::apply(s_book, make, wall_now(), &created)) {
                line = "Notes are full, so I couldn't make that list.";
                return false;
            }
            list = pip::notes::find(s_book, created);
        }
        std::vector<std::string> fresh;
        for (const std::string &item : items) {
            const auto same = [&](const std::string &other) { return same_title(other, item); };
            const bool open = std::any_of(list->items.begin(), list->items.end(), [&](const pip::notes::Item &have) {
                return !have.done && same(have.text);
            });
            if (!open && std::none_of(fresh.begin(), fresh.end(), same)) {
                fresh.push_back(item);
            }
        }
        pip::notes::Edit add;
        add.op = pip::notes::Op::AddItems;
        add.entry = list->id;
        for (const std::string &item : fresh) {
            add.text += item + "\n";
        }
        list_title = list->title;
        const uint32_t first = s_book.next_id;
        if (fresh.empty() || !pip::notes::apply(s_book, add, wall_now())) {
            if (created != 0) {
                pip::notes::Edit remove;
                remove.op = pip::notes::Op::RemoveEntry;
                remove.entry = created;
                pip::notes::apply(s_book, remove, wall_now());
            }
            line = fresh.empty() ? "Those are on " + list_title + " already." : "That list is full.";
            return false;
        }
        added = s_book.next_id - first;
        made_list = created != 0;
        s_last_add = {name, add.entry, made_list, first, s_book.next_id};
    }
    transcript.added_to = list_title;
    if (transcript.accepted_at == 0 && s_wall_valid) {
        transcript.accepted_at = wall_now();  // the keeping clock starts (plan §4.1)
    }
    write_transcript(name, transcript);
    s_notes_edited_on_web = true;  // the main loop saves the book and redraws
    s_voice_changed = true;
    char text[96];
    std::snprintf(text, sizeof(text), "Added %u item%s to %s.", static_cast<unsigned>(added), added == 1 ? "" : "s",
                  list_title.c_str());
    line = text;
    ESP_LOGI(kTag, "voice: %u item%s added to a list%s", static_cast<unsigned>(added), added == 1 ? "" : "s",
             made_list ? " made for them" : "");
    return true;
}

// Takes back the last add, if it came from this note: its items, or the list
// made for them.
bool undo_voice_add(const std::string &name, std::string &line)
{
    {
        BookLock lock(pdMS_TO_TICKS(kNotesWebWaitMs));
        if (!lock.held || s_last_add.name.empty() || s_last_add.name != name) {
            line = "There's nothing to take back.";
            return false;
        }
        pip::notes::Edit remove;
        remove.entry = s_last_add.entry;
        if (s_last_add.created) {
            remove.op = pip::notes::Op::RemoveEntry;
            pip::notes::apply(s_book, remove, wall_now());
        } else {
            remove.op = pip::notes::Op::RemoveItem;
            for (uint32_t id = s_last_add.first_item; id < s_last_add.end_item; ++id) {
                remove.item = id;
                pip::notes::apply(s_book, remove, wall_now());  // any already removed by hand stay gone
            }
        }
        s_last_add = {};
    }
    pip::voice::Transcript transcript;
    if (read_transcript(name, transcript)) {
        transcript.added_to.clear();
        write_transcript(name, transcript);
    }
    s_notes_edited_on_web = true;
    s_voice_changed = true;
    line = "Took them back off the list.";
    ESP_LOGI(kTag, "voice: an add taken back");
    return true;
}

bool web_voice_add(const std::string &name, const std::string &list, const std::vector<std::string> &items,
                   std::string &problem)
{
    return voice_add_items(name, list, items, problem);
}

// Sends waiting voice notes when a transcription service is set, Wi-Fi is
// saved and the battery allows. The service joins Wi-Fi only if some wait.
void request_transcription()
{
    const pip::net::Status net = pip::net::status();
    if (net.voice_service[0] != '\0' && net.wifi_saved && pip::state::background_radio_allowed(s_power, s_battery)) {
        pip::net::request_transcribe();
    }
}

// The network service's hooks, on its task.
std::vector<std::string> net_voice_waiting()
{
    std::vector<std::string> names;
    const std::vector<pip::voice::Note> notes = list_voice_notes();
    for (auto note = notes.rbegin(); note != notes.rend(); ++note) {  // oldest first
        if (!note->has_text) {
            names.push_back(note->name);
        }
    }
    return names;
}

std::string net_voice_claim(const std::string &name)
{
    int64_t epoch = 0;
    struct stat info = {};
    VoiceLock lock;
    if (!s_card || !pip::voice::parse_name(name, epoch) || name == s_recording_name ||
        stat(voice_path(name).c_str(), &info) != 0) {
        return std::string();
    }
    s_claimed_name = name;
    return voice_path(name);
}

void net_voice_done(const std::string &name, bool ok, const std::string &text)
{
    if (ok) {
        pip::voice::Transcript transcript;
        transcript.text = text.substr(0, pip::voice::kMaxTextBytes);
        const bool written = write_transcript(name, transcript);
        // This month's minutes (plan §4.1), counted by the main loop.
        struct stat info = {};
        if (stat(voice_path(name).c_str(), &info) == 0) {
            s_voice_usage_pending += (pip::voice::duration_ms(pip::voice::data_bytes(info.st_size)) + 500) / 1000;
        }
        ESP_LOGI(kTag, "voice: a note's text (%u bytes) %s", static_cast<unsigned>(text.size()),
                 written ? "saved" : "couldn't be saved");
    }
    {
        VoiceLock lock;
        s_claimed_name.clear();
    }
    if (ok) {
        s_voice_changed = true;  // the main loop refreshes the list
    }
}

// The phone page's hooks, on the web server's task.
std::string web_voice_list()
{
    const std::vector<pip::voice::Note> notes = list_voice_notes();
    std::vector<std::string> lists;  // for each note's suggestion
    {
        BookLock lock(pdMS_TO_TICKS(kNotesWebWaitMs));
        if (lock.held) {
            for (const pip::notes::Entry &entry : s_book.entries) {
                if (entry.kind == pip::notes::Kind::List) {
                    lists.push_back(entry.title);
                }
            }
        }
    }
    return pip::voice::to_json(notes, lists);
}

std::string web_voice_path(const std::string &name)
{
    int64_t epoch = 0;
    VoiceLock lock;
    return s_card && pip::voice::parse_name(name, epoch) && name != s_recording_name ? voice_path(name) : std::string();
}

bool web_voice_delete(const std::string &name)
{
    const bool deleted = delete_voice(name);
    if (deleted) {
        s_voice_changed = true;  // the main loop refreshes the list
    }
    return deleted;
}

}  // namespace app
