// Nearby (plan §4.2): Pip's BLE identity, the Pips and Pwnagotchis met, and hellos.
#include "app.h"

namespace app {

std::string social_to_json()
{
    char id[17];
    std::snprintf(id, sizeof(id), "%016llx", static_cast<unsigned long long>(s_social_id));
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", 1);
    cJSON_AddStringToObject(root, "id", id);
    cJSON_AddNumberToObject(root, "seed", s_social_seed);
    char *text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

void new_identity()
{
    s_social_id = (static_cast<uint64_t>(esp_random()) << 32) | esp_random();
    s_social_seed = static_cast<uint16_t>(esp_random());
}

void save_social()
{
    const esp_err_t result = pip::storage::write_atomic(kSocialRecord, social_to_json());
    if (result != ESP_OK) {
        ESP_LOGW(kTag, "social: couldn't save the identity: %s", esp_err_to_name(result));
    }
}

void load_social()
{
    bool loaded = false;
    for (const std::string &copy : pip::storage::read_copies(kSocialRecord)) {
        cJSON *root = cJSON_Parse(copy.c_str());
        if (root != nullptr) {
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(root, "id");
            const cJSON *seed = cJSON_GetObjectItemCaseSensitive(root, "seed");
            if (cJSON_IsString(id) && id->valuestring != nullptr) {
                unsigned long long value = 0;
                std::sscanf(id->valuestring, "%16llx", &value);
                s_social_id = value;
                s_social_seed = cJSON_IsNumber(seed) ? static_cast<uint16_t>(seed->valueint) : 0;
                loaded = s_social_id != 0;
            }
        }
        cJSON_Delete(root);
        if (loaded) {
            break;
        }
    }
    if (!loaded) {
        new_identity();
        save_social();
        ESP_LOGI(kTag, "social: made a new identity");
    }
}

void load_encounters()
{
    for (const std::string &copy : pip::storage::read_copies(kEncountersRecord)) {
        if (s_encounters.from_json(copy.c_str()) && !s_encounters.empty()) {
            break;
        }
    }
}

void save_encounters()
{
    pip::storage::write_atomic(kEncountersRecord, s_encounters.to_json());
}

// The mood byte Pip advertises, from its cheer (0 low .. 4 high).
uint8_t social_mood()
{
    return static_cast<uint8_t>(std::clamp(static_cast<int>(s_pet.cheer) / 25, 0, 4));
}

// Brings the BLE service up on first use (opening Nearby and acting). Returns
// whether it is ready.
bool ensure_social()
{
    if (s_social_started) {
        return true;
    }
    pip::social::ble::Config cfg;
    cfg.pip_id = s_social_id;
    cfg.appearance_seed = s_social_seed;
    cfg.mood = social_mood();
    cfg.flags = 0;
    cfg.name = "Pip";
    if (pip::social::ble::start(cfg)) {
        s_social_started = true;
        ESP_LOGI(kTag, "social: BLE up; internal RAM %u KB free",
                 static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    } else {
        ESP_LOGE(kTag, "social: BLE didn't start");
    }
    return s_social_started;
}

// Drains the sightings from a finished look-around (and its hellos) into the
// encounter journal, logging a new Pip to the Journal. A Pip this one said
// hello to is a mutual meeting (plan §4.2, Stage 1 part 2). Counts only reach
// the log, never ids.
void collect_sightings(pip::ui::Shell &shell)
{
    pip::social::ble::Sighting heard[pip::social::Encounters::kMax];
    const size_t n = pip::social::ble::take_sightings(heard, pip::social::Encounters::kMax);
    int met_new = 0;
    int greeted = 0;
    for (size_t i = 0; i < n; ++i) {
        const std::string name = heard[i].name;
        if (s_encounters.note(pip::social::PeerKind::Pip, heard[i].pip_id, name, heard[i].rssi, wall_now())) {
            ++met_new;
        }
        if (heard[i].mutual) {
            s_encounters.set_mutual(pip::social::PeerKind::Pip, heard[i].pip_id, pip::social::Mutual::Yes);
            ++greeted;
        }
    }
    if (n > 0 && s_journal_ok) {
        save_encounters();
    }
    if (met_new > 0) {
        add_event(shell, {wall_now(), pip::state::EventKind::MetPip,
                          static_cast<int32_t>(s_encounters.size()), 0});
        ESP_LOGI(kTag, "social: met %d new Pip(s)", met_new);
    }
    if (n > 0) {
        ESP_LOGI(kTag, "social: said hello to %d of %u Pip(s)", greeted, static_cast<unsigned>(n));
    }
}

// Pips that said hello to this one while it was Visible: mutual meetings
// (plan §4.2, Stage 1 part 2), saved to the encounter journal. A Pip new to
// this one is a Journal event, as after a look-around. Counts only.
void collect_greetings(pip::ui::Shell &shell)
{
    pip::social::ble::Greeting hellos[8];
    const size_t n = pip::social::ble::take_greetings(hellos, 8);
    if (n == 0) {
        return;
    }
    int met_new = 0;
    for (size_t i = 0; i < n; ++i) {
        if (s_encounters.note(pip::social::PeerKind::Pip, hellos[i].pip_id, "", hellos[i].rssi, wall_now())) {
            ++met_new;
        }
        s_encounters.set_mutual(pip::social::PeerKind::Pip, hellos[i].pip_id, pip::social::Mutual::Yes);
    }
    if (s_journal_ok) {
        save_encounters();
    }
    if (met_new > 0) {
        add_event(shell, {wall_now(), pip::state::EventKind::MetPip,
                          static_cast<int32_t>(s_encounters.size()), 0});
    }
    ESP_LOGI(kTag, "social: %u Pip(s) said hello (%d new)", static_cast<unsigned>(n), met_new);
}

// Drains Pwnagotchi peers heard while listening (plan §4.2, Stage 2) into the
// same encounter journal, with kind = Pwnagotchi. The pet reacts in the Listen
// view (shell.set_listening); here we only persist and log counts. pip_net
// hands over a hashed id and name, never the full identity or an address.
void collect_pwn_sightings(pip::ui::Shell &shell)
{
    constexpr size_t kPwnDrainMax = 16;  // pip_net tracks at most this many peers a session
    pip::net::PwnSighting heard[kPwnDrainMax];
    const size_t n = pip::net::take_pwn_sightings(heard, kPwnDrainMax);
    int met_new = 0;
    for (size_t i = 0; i < n; ++i) {
        if (s_encounters.note(pip::social::PeerKind::Pwnagotchi, heard[i].peer_id, heard[i].name, heard[i].rssi,
                              wall_now())) {
            ++met_new;
        }
    }
    if (n > 0 && s_journal_ok) {
        save_encounters();
    }
    if (met_new > 0) {
        add_event(shell, {wall_now(), pip::state::EventKind::MetPwnagotchi, static_cast<int32_t>(met_new), 0});
        ESP_LOGI(kTag, "social: met %d new Pwnagotchi(s)", met_new);
    }
}

}  // namespace app
