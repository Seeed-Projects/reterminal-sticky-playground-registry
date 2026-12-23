#include "pip/env/history.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "cJSON.h"

namespace pip::env {
namespace {

constexpr int kSlots = History::kSlots;

int index_of(int64_t slot)
{
    return static_cast<int>(((slot % kSlots) + kSlots) % kSlots);
}

bool plausible(const Indoor &reading)
{
    return reading.valid && std::isfinite(reading.celsius) && std::isfinite(reading.humidity) &&
           reading.celsius >= -40 && reading.celsius <= 125 && reading.humidity >= 0 && reading.humidity <= 100;
}

bool in_window(const History &history, int64_t slot)
{
    return history.newest > 0 && slot <= history.newest && slot > history.newest - kSlots;
}

}  // namespace

void clear(History &history)
{
    history.newest = 0;
    std::fill(std::begin(history.tenths), std::end(history.tenths), 0);
    std::fill(std::begin(history.humidity), std::end(history.humidity), History::kNone);
}

int64_t slot_of(int64_t epoch)
{
    return epoch / History::kSlotS;
}

int64_t seconds_to_next_slot(int64_t epoch)
{
    return (slot_of(epoch) + 1) * History::kSlotS - epoch;
}

bool record(History &history, int64_t epoch, const Indoor &reading)
{
    if (epoch <= 0 || !plausible(reading)) {
        return false;
    }
    const int64_t slot = slot_of(epoch);
    if (history.newest <= 0) {
        clear(history);
        history.newest = slot;
    }
    if (slot > history.newest) {
        // Half hours with no reading (asleep without wakes, or the sensor failed) stay empty.
        const int64_t gap = std::min<int64_t>(slot - history.newest, kSlots);
        for (int64_t s = slot - gap + 1; s <= slot; ++s) {
            history.humidity[index_of(s)] = History::kNone;
        }
        history.newest = slot;
    } else if (!in_window(history, slot)) {
        return false;
    }
    const int i = index_of(slot);
    if (history.humidity[i] != History::kNone) {
        return false;
    }
    history.tenths[i] = static_cast<int16_t>(std::lround(reading.celsius * 10));
    history.humidity[i] = static_cast<uint8_t>(std::lround(reading.humidity));
    return true;
}

bool wants_reading(const History &history, int64_t epoch)
{
    if (epoch <= 0) {
        return false;
    }
    const int64_t slot = slot_of(epoch);
    if (history.newest <= 0 || slot > history.newest) {
        return true;
    }
    return in_window(history, slot) && history.humidity[index_of(slot)] == History::kNone;
}

bool reading_at(const History &history, int64_t slot, Indoor &out)
{
    if (!in_window(history, slot) || history.humidity[index_of(slot)] == History::kNone) {
        return false;
    }
    out.valid = true;
    out.celsius = history.tenths[index_of(slot)] / 10.0f;
    out.humidity = history.humidity[index_of(slot)];
    return true;
}

std::string to_json(const History &history)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", 1);
    cJSON_AddNumberToObject(root, "newest", static_cast<double>(history.newest > 0 ? history.newest : 0));
    cJSON *tenths = cJSON_AddArrayToObject(root, "t");
    cJSON *humidity = cJSON_AddArrayToObject(root, "h");
    for (int64_t slot = history.newest - kSlots + 1; slot <= history.newest; ++slot) {
        Indoor reading;
        const bool present = reading_at(history, slot, reading);
        cJSON_AddItemToArray(tenths, present ? cJSON_CreateNumber(history.tenths[index_of(slot)]) : cJSON_CreateNull());
        cJSON_AddItemToArray(humidity,
                             present ? cJSON_CreateNumber(history.humidity[index_of(slot)]) : cJSON_CreateNull());
    }
    char *text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

bool from_json(const std::string &json, History &out)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "v");
    const cJSON *newest = cJSON_GetObjectItemCaseSensitive(root, "newest");
    const cJSON *tenths = cJSON_GetObjectItemCaseSensitive(root, "t");
    const cJSON *humidity = cJSON_GetObjectItemCaseSensitive(root, "h");
    bool ok = cJSON_IsNumber(version) && version->valuedouble == 1 && cJSON_IsNumber(newest) &&
              newest->valuedouble >= 0 && newest->valuedouble < 1e12 &&
              newest->valuedouble == std::floor(newest->valuedouble) && cJSON_IsArray(tenths) &&
              cJSON_IsArray(humidity) && cJSON_GetArraySize(tenths) == kSlots &&
              cJSON_GetArraySize(humidity) == kSlots;
    History history;
    clear(history);
    if (ok) {
        history.newest = static_cast<int64_t>(newest->valuedouble);
        for (int i = 0; i < kSlots && history.newest > 0; ++i) {
            const cJSON *t = cJSON_GetArrayItem(tenths, i);
            const cJSON *h = cJSON_GetArrayItem(humidity, i);
            if (cJSON_IsNull(t) && cJSON_IsNull(h)) {
                continue;
            }
            if (!cJSON_IsNumber(t) || !cJSON_IsNumber(h) || t->valuedouble < -400 || t->valuedouble > 1250 ||
                h->valuedouble < 0 || h->valuedouble > 100) {
                ok = false;
                break;
            }
            const int at = index_of(history.newest - kSlots + 1 + i);
            history.tenths[at] = static_cast<int16_t>(std::lround(t->valuedouble));
            history.humidity[at] = static_cast<uint8_t>(std::lround(h->valuedouble));
        }
    }
    cJSON_Delete(root);
    if (ok) {
        out = history;
    }
    return ok;
}

}  // namespace pip::env
