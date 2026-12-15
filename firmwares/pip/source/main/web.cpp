// The phone page's hooks for notes, backup and restore.
#include "app.h"

namespace app {

// The phone page's view of the notes; runs on the web server's task.
std::string web_read_notes()
{
    BookLock lock(pdMS_TO_TICKS(kNotesWebWaitMs));
    return lock.held ? pip::notes::to_json(s_book) : std::string();
}

bool web_edit_notes(const std::string &json, std::string &notes)
{
    pip::notes::Edit edit;
    if (!pip::notes::parse_edit(json, edit)) {
        return false;
    }
    BookLock lock(pdMS_TO_TICKS(kNotesWebWaitMs));
    if (!lock.held || !pip::notes::apply(s_book, edit, wall_now())) {
        return false;
    }
    notes = pip::notes::to_json(s_book);
    s_notes_edited_on_web = true;
    return true;
}

// The phone page's backup: the newest saved copy of each record (the notes
// as they are now, since the page may have just edited them) and the settings.
std::string web_backup()
{
    pip::backup::Bundle bundle;
    bundle.made_at = wall_now();
    bundle.firmware = esp_app_get_description()->version;
    for (const char *name : pip::backup::kRecords) {
        std::string contents;
        if (std::strcmp(name, kNotesRecord) == 0) {
            BookLock lock(pdMS_TO_TICKS(kNotesWebWaitMs));
            if (!lock.held) {
                return std::string();
            }
            contents = pip::notes::to_json(s_book);
        } else {
            contents = pip::backup::newest_copy(name, pip::storage::read_copies(name));
        }
        if (!contents.empty()) {
            bundle.records.emplace_back(name, contents);
        }
    }
    bundle.has_settings = true;
    bundle.settings = pip::net::saved_settings();
    return pip::backup::to_json(bundle);
}

bool web_restore(const std::string &json, std::string &problem)
{
    if (s_restore_ready) {
        problem = "Pip is already restoring a backup.";
        return false;
    }
    pip::backup::Bundle bundle;
    if (!pip::backup::from_json(json, bundle, problem)) {
        return false;
    }
    s_restore = std::move(bundle);
    s_restore_ready = true;  // the main loop takes it from here
    return true;
}

}  // namespace app
