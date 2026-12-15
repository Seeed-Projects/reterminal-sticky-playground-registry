#include "pip/state/pet_state.h"

#include <cmath>
#include <memory>

#include "cJSON.h"

namespace pip::state {
namespace {

using JsonPtr = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

// Reads a whole number in [low, high] (all values here fit a double exactly).
bool read_whole(const cJSON *object, const char *key, double low, double high, double &out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsNumber(item)) {
        return false;
    }
    const double value = item->valuedouble;
    if (value < low || value > high || value != std::floor(value)) {
        return false;
    }
    out = value;
    return true;
}

bool read_count(const cJSON *object, const char *key, uint32_t &out)
{
    double value = 0;
    if (!read_whole(object, key, 0, 4294967295.0, value)) {
        return false;
    }
    out = static_cast<uint32_t>(value);
    return true;
}

bool read_time(const cJSON *object, const char *key, int64_t &out)
{
    double value = 0;
    if (!read_whole(object, key, 0, 9007199254740991.0, value)) {
        return false;
    }
    out = static_cast<int64_t>(value);
    return true;
}

bool read_level(const cJSON *object, const char *key, int &out)
{
    double value = 0;
    if (!read_whole(object, key, 0, kMoodMax, value)) {
        return false;
    }
    out = static_cast<int>(value);
    return true;
}

}  // namespace

std::string to_json(const PetState &state)
{
    JsonPtr root(cJSON_CreateObject(), cJSON_Delete);
    cJSON_AddNumberToObject(root.get(), "v", kPetStateVersion);
    cJSON_AddNumberToObject(root.get(), "seq", state.seq);
    cJSON_AddStringToObject(root.get(), "name", state.name.c_str());
    cJSON_AddNumberToObject(root.get(), "seed", state.seed);
    cJSON_AddNumberToObject(root.get(), "hatched_at", static_cast<double>(state.hatched_at));
    cJSON_AddNumberToObject(root.get(), "last_seen", static_cast<double>(state.last_seen));
    cJSON_AddNumberToObject(root.get(), "boots", state.boots);
    cJSON_AddNumberToObject(root.get(), "tickles", state.tickles);
    cJSON_AddNumberToObject(root.get(), "cheer", state.cheer);
    cJSON_AddNumberToObject(root.get(), "energy", state.energy);
    cJSON_AddNumberToObject(root.get(), "focus_sessions", state.focus_sessions);
    cJSON_AddNumberToObject(root.get(), "focus_minutes", state.focus_minutes);
    cJSON_AddNumberToObject(root.get(), "networks_met", state.networks_met);
    if (state.tune_day != 0) {
        cJSON_AddNumberToObject(root.get(), "tune_day", state.tune_day);  // optional: older copies lack it
    }
    char *text = cJSON_PrintUnformatted(root.get());
    std::string json = text != nullptr ? text : "";
    cJSON_free(text);
    return json;
}

bool from_json(const std::string &json, PetState &state)
{
    if (json.empty()) {
        return false;
    }
    JsonPtr root(cJSON_ParseWithLength(json.data(), json.size()), cJSON_Delete);
    if (!cJSON_IsObject(root.get())) {
        return false;
    }
    uint32_t version = 0;
    if (!read_count(root.get(), "v", version) || version < 1 || version > kPetStateVersion) {
        return false;
    }

    // Fields every version has.
    PetState parsed;
    if (!read_count(root.get(), "seq", parsed.seq) || !read_count(root.get(), "boots", parsed.boots) ||
        !read_count(root.get(), "tickles", parsed.tickles)) {
        return false;
    }
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root.get(), "name");
    if (!cJSON_IsString(name) || name->valuestring == nullptr) {
        return false;
    }
    parsed.name = name->valuestring;
    if (parsed.name.empty() || parsed.name.size() > kMaxNameLength) {
        return false;
    }

    // Added in version 2; a version 1 copy keeps the defaults.
    if (version >= 2) {
        if (!read_count(root.get(), "seed", parsed.seed) || !read_time(root.get(), "hatched_at", parsed.hatched_at) ||
            !read_time(root.get(), "last_seen", parsed.last_seen) || !read_level(root.get(), "cheer", parsed.cheer) ||
            !read_level(root.get(), "energy", parsed.energy) ||
            !read_count(root.get(), "focus_sessions", parsed.focus_sessions) ||
            !read_count(root.get(), "focus_minutes", parsed.focus_minutes)) {
            return false;
        }
    }
    // Added in version 3.
    if (version >= 3 && !read_count(root.get(), "networks_met", parsed.networks_met)) {
        return false;
    }
    // Optional (2026-11-20, holiday tunes): absent is 0; present must be valid.
    if (cJSON_GetObjectItemCaseSensitive(root.get(), "tune_day") != nullptr &&
        !read_count(root.get(), "tune_day", parsed.tune_day)) {
        return false;
    }
    state = parsed;
    return true;
}

int load_newest(const std::vector<std::string> &copies, PetState &state)
{
    int best = -1;
    PetState best_state;
    for (size_t i = 0; i < copies.size(); ++i) {
        PetState candidate;
        if (from_json(copies[i], candidate) && (best < 0 || candidate.seq > best_state.seq)) {
            best = static_cast<int>(i);
            best_state = candidate;
        }
    }
    if (best >= 0) {
        state = best_state;
    }
    return best;
}

}  // namespace pip::state
