#include "pip/state/screen.h"

#include <strings.h>

#include "cJSON.h"

namespace pip::state {

namespace {

constexpr size_t kMaxPictureName = 64;

}  // namespace

const char *sleep_show_name(SleepShow show)
{
    switch (show) {
    case SleepShow::Picture:
        return "picture";
    case SleepShow::PictureWithPip:
        return "both";
    case SleepShow::Book:
        return "book";
    case SleepShow::Pip:
        break;
    }
    return "pip";
}

bool sleep_show_from_name(const std::string &name, SleepShow &show)
{
    for (const SleepShow each : {SleepShow::Pip, SleepShow::Picture, SleepShow::PictureWithPip, SleepShow::Book}) {
        if (name == sleep_show_name(each)) {
            show = each;
            return true;
        }
    }
    return false;
}

const char *picture_change_name(PictureChange change)
{
    switch (change) {
    case PictureChange::EachSleep:
        return "sleep";
    case PictureChange::Hourly:
        return "hour";
    case PictureChange::Daily:
        return "day";
    case PictureChange::Never:
        break;
    }
    return "never";
}

bool picture_change_from_name(const std::string &name, PictureChange &change)
{
    for (const PictureChange each :
         {PictureChange::Never, PictureChange::EachSleep, PictureChange::Hourly, PictureChange::Daily}) {
        if (name == picture_change_name(each)) {
            change = each;
            return true;
        }
    }
    return false;
}

PictureChange next_change(PictureChange change)
{
    switch (change) {
    case PictureChange::Never:
        return PictureChange::EachSleep;
    case PictureChange::EachSleep:
        return PictureChange::Hourly;
    case PictureChange::Hourly:
        return PictureChange::Daily;
    case PictureChange::Daily:
        break;
    }
    return PictureChange::Never;
}

int64_t change_period_s(PictureChange change)
{
    switch (change) {
    case PictureChange::EachSleep:
        return 0;
    case PictureChange::Hourly:
        return 60 * 60;
    case PictureChange::Daily:
        return 24 * 60 * 60;
    case PictureChange::Never:
        break;
    }
    return -1;
}

bool picture_due(PictureChange change, int64_t shown_at, int64_t at)
{
    const int64_t period = change_period_s(change);
    if (period <= 0 || shown_at <= 0 || at <= 0) {
        return false;
    }
    return at - shown_at >= period - kChangeEarlyS;
}

std::string next_picture(const std::vector<std::string> &names, const std::string &current)
{
    if (names.empty()) {
        return std::string();
    }
    for (const std::string &name : names) {
        if (strcasecmp(name.c_str(), current.c_str()) > 0) {
            return name;
        }
    }
    return names.front();
}

// {"v":2,"seq":N,"portrait":true,"turned":false,"sleep":"both","picture":"Beach.p2b","change":"hour",
//  "outfits":true}
// ("change" and "outfits" came later in version 2: without them, Never and on.)
std::string to_json(const ScreenPrefs &prefs)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", 2);
    cJSON_AddNumberToObject(root, "seq", prefs.seq);
    cJSON_AddBoolToObject(root, "portrait", prefs.portrait);
    cJSON_AddBoolToObject(root, "turned", prefs.turned);
    cJSON_AddStringToObject(root, "sleep", sleep_show_name(prefs.sleep));
    cJSON_AddStringToObject(root, "picture", prefs.picture.c_str());
    cJSON_AddStringToObject(root, "change", picture_change_name(prefs.change));
    cJSON_AddBoolToObject(root, "outfits", prefs.outfits);
    char *text = cJSON_PrintUnformatted(root);
    std::string json = text != nullptr ? text : std::string();
    cJSON_free(text);
    cJSON_Delete(root);
    return json;
}

ScreenPrefs fresh_screen()
{
    ScreenPrefs prefs;
    prefs.portrait = true;
    prefs.turned = false;
    return prefs;
}

bool from_json(const std::string &json, ScreenPrefs &out)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "v");
    const cJSON *seq = cJSON_GetObjectItemCaseSensitive(root, "seq");
    const cJSON *portrait = cJSON_GetObjectItemCaseSensitive(root, "portrait");
    const cJSON *turned = cJSON_GetObjectItemCaseSensitive(root, "turned");
    const cJSON *sleep = cJSON_GetObjectItemCaseSensitive(root, "sleep");
    const cJSON *picture = cJSON_GetObjectItemCaseSensitive(root, "picture");
    const cJSON *change = cJSON_GetObjectItemCaseSensitive(root, "change");
    const cJSON *outfits = cJSON_GetObjectItemCaseSensitive(root, "outfits");
    const bool v1 = cJSON_IsNumber(version) && version->valuedouble == 1;
    const bool v2 = cJSON_IsNumber(version) && version->valuedouble == 2;
    SleepShow show = SleepShow::Pip;
    PictureChange changes = PictureChange::Never;
    bool ok = (v1 || v2) && cJSON_IsNumber(seq) && seq->valuedouble >= 0 && seq->valuedouble <= 4294967295.0 &&
              cJSON_IsBool(portrait) && cJSON_IsBool(turned);
    if (ok && v2) {
        ok = cJSON_IsString(sleep) && cJSON_IsString(picture) &&
             std::string(picture->valuestring).size() <= kMaxPictureName;
        ok = ok && sleep_show_from_name(sleep->valuestring, show);
        // Missing (older files) or a name this firmware doesn't know: Never.
        if (ok && cJSON_IsString(change)) {
            picture_change_from_name(change->valuestring, changes);
        }
    }
    if (ok) {
        out.seq = static_cast<uint32_t>(seq->valuedouble);
        out.portrait = cJSON_IsTrue(portrait);
        out.turned = cJSON_IsTrue(turned);
        out.sleep = show;
        out.picture = v2 ? picture->valuestring : "";
        out.change = changes;
        out.outfits = !cJSON_IsFalse(outfits);  // on unless turned off
    }
    cJSON_Delete(root);
    return ok;
}

int load_newest(const std::vector<std::string> &copies, ScreenPrefs &out)
{
    int best = -1;
    ScreenPrefs newest;
    for (size_t i = 0; i < copies.size(); ++i) {
        ScreenPrefs candidate;
        if (!copies[i].empty() && from_json(copies[i], candidate) && (best < 0 || candidate.seq > newest.seq)) {
            best = static_cast<int>(i);
            newest = candidate;
        }
    }
    if (best >= 0) {
        out = newest;
    }
    return best;
}

}  // namespace pip::state
