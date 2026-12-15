// The Wi-Fi tool's device side: networks met (the survey and listening) and captures.
#include "app.h"

namespace app {

void load_seen()
{
    bool loaded = false;
    for (const std::string &copy : pip::storage::read_copies(kSeenRecord)) {
        pip::net::Seen candidate;
        if (candidate.from_json(copy) && (!loaded || candidate.total() > s_seen.total())) {
            s_seen = candidate;
            loaded = true;
        }
    }
    if (!loaded) {
        s_seen = pip::net::Seen(esp_random());  // a new salt for this unit's hashes
    }
}

// A finished scan for the Wi-Fi tool: which networks are new to Pip.
void take_survey(pip::ui::Shell &shell, bool storage_ok)
{
    static pip::net::Survey survey;  // 1.5 KB: off the main stack
    survey = pip::net::survey();
    if (survey.revision == s_survey_revision) {
        return;
    }
    s_survey_revision = survey.revision;
    bool is_new[pip::net::kSurveyMax] = {};
    int fresh = 0;
    for (int i = 0; i < survey.count; ++i) {
        is_new[i] = s_seen.meet(survey.networks[i].bssid);
        fresh += is_new[i] ? 1 : 0;
    }
    if (fresh > 0 && storage_ok) {
        const esp_err_t result = pip::storage::write_atomic(kSeenRecord, s_seen.to_json());
        ESP_LOGI(kTag, "saved the networks met: %s", esp_err_to_name(result));
    }
    ESP_LOGI(kTag, "survey: %d shown, %d new to Pip", survey.count, fresh);
    shell.set_survey(survey, is_new, fresh, wall_now(), now_ms());
}

// Checks the networks heard beaconing while listening against the shared Seen
// store (plan §4.3), so passive listening feeds "networks met" like the survey
// does. Seen::meet() is idempotent and shared with the survey, so a network is
// counted once however Pip first hears it. Addresses never reach the screen,
// the log or a backup.
//
// Channel hopping turns networks up one by one, so they're only added up here;
// finish_listen_networks() saves the Seen store and counts them once the
// session ends. A reset mid-session loses both together, so nothing counts twice.
void collect_listen_networks(pip::ui::Shell &shell)
{
    static uint8_t bssids[pip::net::ListenTally::kMaxNetworks][6];
    const size_t n = pip::net::listen_networks(bssids, pip::net::ListenTally::kMaxNetworks);
    int fresh = 0;
    for (size_t i = 0; i < n; ++i) {
        if (s_seen.meet(bssids[i])) {
            ++fresh;
        }
    }
    if (fresh > 0) {
        shell.networks_heard(fresh);
        s_seen_unsaved = true;
    }
}

// The listening session ended, or Pip is going to sleep: a last look at the
// tally (it keeps its networks until the next session starts), then one save
// of the Seen store and one count, Journal event and reaction for the session.
void finish_listen_networks(pip::ui::Shell &shell, bool storage_ok)
{
    collect_listen_networks(shell);
    s_listen_session = false;
    if (s_seen_unsaved && storage_ok) {
        const esp_err_t result = pip::storage::write_atomic(kSeenRecord, s_seen.to_json());
        ESP_LOGI(kTag, "saved the networks met: %s", esp_err_to_name(result));
    }
    s_seen_unsaved = false;
    const int counted = shell.listen_finished(wall_now(), now_ms());
    ESP_LOGI(kTag, "listen: %d network(s) new to Pip this session", counted);
}

// Wi-Fi captures on the card (pip/capture): the phone page lists, downloads
// and deletes them. The files hold nearby traffic, so they never leave the
// card except through the PIN-guarded page, and never by a name in the log.
constexpr char kCaptureDir[] = "/sdcard/pip/capture";

bool is_capture_name(const std::string &name)
{
    if (name.size() < 8 || name.front() != 'c' || name.find('/') != std::string::npos ||
        name.find("..") != std::string::npos) {
        return false;
    }
    return name.compare(name.size() - 5, 5, ".pcap") == 0;
}

int64_t capture_epoch(const std::string &name)
{
    char *end = nullptr;
    const long long tag = std::strtoll(name.c_str() + 1, &end, 10);  // c<tag>-<seq>.pcap
    return end != nullptr && *end == '-' && tag > 1600000000LL ? tag : 0;
}

std::string web_captures_list()
{
    std::string json = "[";
    DIR *dir = s_card ? opendir(kCaptureDir) : nullptr;
    if (dir != nullptr) {
        bool first = true;
        for (dirent *entry; (entry = readdir(dir)) != nullptr;) {
            const std::string name = entry->d_name;
            if (!is_capture_name(name)) {
                continue;
            }
            struct stat info = {};
            const std::string path = std::string(kCaptureDir) + "/" + name;
            const long size = stat(path.c_str(), &info) == 0 ? static_cast<long>(info.st_size) : 0;
            char row[160];
            std::snprintf(row, sizeof(row), "%s{\"name\":\"%s\",\"size\":%ld,\"created_at\":%lld}", first ? "" : ",",
                          name.c_str(), size, static_cast<long long>(capture_epoch(name)));
            json += row;
            first = false;
        }
        closedir(dir);
    }
    json += "]";
    return json;
}

std::string web_capture_path(const std::string &name)
{
    return s_card && is_capture_name(name) ? std::string(kCaptureDir) + "/" + name : std::string();
}

bool web_capture_delete(const std::string &name)
{
    return s_card && is_capture_name(name) && unlink((std::string(kCaptureDir) + "/" + name).c_str()) == 0;
}

}  // namespace app
