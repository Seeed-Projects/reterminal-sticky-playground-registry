#include "pip/backup/backup.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#include "cJSON.h"
#include "pip/books/places.h"
#include "pip/net/wire.h"
#include "pip/notes/notes.h"
#include "pip/state/journal.h"
#include "pip/state/life.h"
#include "pip/state/pet_state.h"
#include "pip/state/screen.h"
#include "pip/sudoku/game.h"
#include "pip/voice/voice.h"

namespace pip::backup {
namespace {

bool known(const std::string &name)
{
    for (const char *record : kRecords) {
        if (name == record) {
            return true;
        }
    }
    return false;
}

const char *what(const std::string &name)
{
    return name == "pet.json"       ? "Pip's own memories"
           : name == "notes.json"    ? "the notes and lists"
           : name == "journal.json"  ? "the Journal"
           : name == "screen.json"   ? "how the screen is held"
           : name == "life.json"     ? "the life counter's game"
           : name == "reader.json"   ? "the reading places and bookmarks"
           : name == "voice.json"    ? "the voice notes' settings"
                                     : "the Sudoku game";
}

bool copy_text(const cJSON *item, char *out, size_t size)
{
    if (!cJSON_IsString(item) || std::strlen(item->valuestring) >= size) {
        return false;
    }
    std::snprintf(out, size, "%s", item->valuestring);
    return true;
}

bool read_settings(const cJSON *object, net::Settings &out)
{
    net::Settings settings;
    const cJSON *latitude = cJSON_GetObjectItemCaseSensitive(object, "latitude");
    const cJSON *longitude = cJSON_GetObjectItemCaseSensitive(object, "longitude");
    const cJSON *fahrenheit = cJSON_GetObjectItemCaseSensitive(object, "fahrenheit");
    const cJSON *twelve_hour = cJSON_GetObjectItemCaseSensitive(object, "twelve_hour");
    if (!cJSON_IsObject(object) || !copy_text(cJSON_GetObjectItemCaseSensitive(object, "place"), settings.place,
                                              sizeof(settings.place)) ||
        !copy_text(cJSON_GetObjectItemCaseSensitive(object, "zone"), settings.zone_name, sizeof(settings.zone_name)) ||
        !copy_text(cJSON_GetObjectItemCaseSensitive(object, "zone_rule"), settings.zone_rule,
                   sizeof(settings.zone_rule)) ||
        !cJSON_IsNumber(latitude) || !cJSON_IsNumber(longitude) || !cJSON_IsBool(fahrenheit) ||
        !cJSON_IsBool(twelve_hour)) {
        return false;
    }
    settings.latitude = latitude->valuedouble;
    settings.longitude = longitude->valuedouble;
    settings.fahrenheit = cJSON_IsTrue(fahrenheit);
    settings.twelve_hour = cJSON_IsTrue(twelve_hour);
    if (settings.place[0] != '\0' &&
        (notes::clean(settings.place, sizeof(settings.place) - 1, false) != settings.place ||
         !std::isfinite(settings.latitude) || !std::isfinite(settings.longitude) ||
         std::fabs(settings.latitude) > 90 || std::fabs(settings.longitude) > 180)) {
        return false;
    }
    if ((settings.zone_name[0] != '\0' || settings.zone_rule[0] != '\0') &&
        !net::check_zone(settings.zone_name, settings.zone_rule)) {
        return false;
    }
    // Optional: backups from before birthdays (plan §3.11) have none.
    const cJSON *birthday = cJSON_GetObjectItemCaseSensitive(object, "birthday");
    if (birthday != nullptr) {
        const cJSON *month = cJSON_GetObjectItemCaseSensitive(birthday, "month");
        const cJSON *day = cJSON_GetObjectItemCaseSensitive(birthday, "day");
        if (!cJSON_IsNumber(month) || !cJSON_IsNumber(day) || month->valuedouble != month->valueint ||
            day->valuedouble != day->valueint || month->valueint == 0 ||
            !net::check_birthday(month->valueint, day->valueint)) {
            return false;
        }
        settings.birthday_month = month->valueint;
        settings.birthday_day = day->valueint;
    }
    out = settings;
    return true;
}

}  // namespace

bool valid_record(const std::string &name, const std::string &contents)
{
    if (name == "pet.json") {
        state::PetState pet;
        return state::from_json(contents, pet);
    }
    if (name == "notes.json") {
        notes::Book book;
        return notes::from_json(contents, book);
    }
    if (name == "sudoku.json") {
        sudoku::Game game;
        return sudoku::from_json(contents, game);
    }
    if (name == "journal.json") {
        state::Journal journal;
        return state::from_json(contents, journal);
    }
    if (name == "screen.json") {
        state::ScreenPrefs prefs;
        return state::from_json(contents, prefs);
    }
    if (name == "life.json") {
        state::LifeGame game;
        return state::from_json(contents, game);
    }
    if (name == "reader.json") {
        books::ReaderState places;
        return books::from_json(contents, places);
    }
    if (name == "voice.json") {
        voice::VoiceSettings settings;
        return voice::from_json(contents, settings);
    }
    return false;
}

std::string newest_copy(const std::string &name, const std::vector<std::string> &copies)
{
    int used = -1;
    if (name == "pet.json") {
        state::PetState pet;
        used = state::load_newest(copies, pet);
    } else if (name == "notes.json") {
        notes::Book book;
        used = notes::load_newest(copies, book);
    } else if (name == "sudoku.json") {
        sudoku::Game game;
        used = sudoku::load_newest(copies, game);
    } else if (name == "journal.json") {
        state::Journal journal;
        used = state::load_newest(copies, journal);
    } else if (name == "screen.json") {
        state::ScreenPrefs prefs;
        used = state::load_newest(copies, prefs);
    } else if (name == "life.json") {
        state::LifeGame game;
        used = state::load_newest(copies, game);
    } else if (name == "reader.json") {
        books::ReaderState places;
        used = books::load_newest(copies, places);
    } else if (name == "voice.json") {
        voice::VoiceSettings settings;
        used = voice::load_newest(copies, settings);
    }
    return used >= 0 ? copies[used] : std::string();
}

std::string to_json(const Bundle &bundle)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "pip_backup", 1);
    cJSON_AddNumberToObject(root, "made_at", static_cast<double>(bundle.made_at));
    cJSON_AddStringToObject(root, "firmware", bundle.firmware.c_str());
    cJSON *records = cJSON_AddObjectToObject(root, "records");
    for (const auto &[name, contents] : bundle.records) {
        cJSON *record = cJSON_ParseWithLength(contents.data(), contents.size());
        if (record != nullptr) {
            cJSON_AddItemToObject(records, name.c_str(), record);
        }
    }
    if (bundle.has_settings) {
        const net::Settings &s = bundle.settings;
        cJSON *settings = cJSON_AddObjectToObject(root, "settings");
        cJSON_AddStringToObject(settings, "place", s.place);
        cJSON_AddNumberToObject(settings, "latitude", s.latitude);
        cJSON_AddNumberToObject(settings, "longitude", s.longitude);
        cJSON_AddBoolToObject(settings, "fahrenheit", s.fahrenheit);
        cJSON_AddStringToObject(settings, "zone", s.zone_name);
        cJSON_AddStringToObject(settings, "zone_rule", s.zone_rule);
        cJSON_AddBoolToObject(settings, "twelve_hour", s.twelve_hour);
        if (s.birthday_month != 0) {
            cJSON *birthday = cJSON_AddObjectToObject(settings, "birthday");
            cJSON_AddNumberToObject(birthday, "month", s.birthday_month);
            cJSON_AddNumberToObject(birthday, "day", s.birthday_day);
        }
    }
    char *text = cJSON_Print(root);  // indented: people may open the file
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

bool from_json(const std::string &json, Bundle &out, std::string &problem)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    const cJSON *format = cJSON_GetObjectItemCaseSensitive(root, "pip_backup");
    const cJSON *made_at = cJSON_GetObjectItemCaseSensitive(root, "made_at");
    const cJSON *firmware = cJSON_GetObjectItemCaseSensitive(root, "firmware");
    const cJSON *records = cJSON_GetObjectItemCaseSensitive(root, "records");
    const cJSON *settings = cJSON_GetObjectItemCaseSensitive(root, "settings");
    Bundle bundle;
    bool ok = false;
    if (!cJSON_IsObject(root) || !cJSON_IsNumber(format)) {
        problem = "That isn't a Pip backup.";
    } else if (format->valuedouble != 1) {
        problem = "That backup comes from a newer Pip. Update Pip first.";
    } else if (!cJSON_IsObject(records) || (settings != nullptr && !cJSON_IsObject(settings))) {
        problem = "That backup is damaged.";
    } else {
        ok = true;
        bundle.made_at = cJSON_IsNumber(made_at) ? static_cast<int64_t>(made_at->valuedouble) : 0;
        bundle.firmware = cJSON_IsString(firmware) ? firmware->valuestring : "";
        const cJSON *record = nullptr;
        cJSON_ArrayForEach(record, records)
        {
            const std::string name = record->string != nullptr ? record->string : "";
            char *text = cJSON_PrintUnformatted(record);
            const std::string contents = text != nullptr ? text : "";
            cJSON_free(text);
            if (!known(name)) {
                problem = "That backup holds something Pip doesn't know.";
                ok = false;
                break;
            }
            if (!cJSON_IsObject(record) || !valid_record(name, contents)) {
                problem = std::string("That backup's copy of ") + what(name) + " is damaged. Nothing was changed.";
                ok = false;
                break;
            }
            bool repeated = false;
            for (const auto &kept : bundle.records) {
                repeated = repeated || kept.first == name;
            }
            if (repeated) {
                problem = "That backup is damaged.";
                ok = false;
                break;
            }
            bundle.records.emplace_back(name, contents);
        }
        if (ok && settings != nullptr) {
            bundle.has_settings = read_settings(settings, bundle.settings);
            if (!bundle.has_settings) {
                problem = "That backup's settings are damaged. Nothing was changed.";
                ok = false;
            }
        }
        if (ok && bundle.records.empty() && !bundle.has_settings) {
            problem = "That backup is empty.";
            ok = false;
        }
    }
    cJSON_Delete(root);
    if (ok) {
        out = std::move(bundle);
    }
    return ok;
}

}  // namespace pip::backup
