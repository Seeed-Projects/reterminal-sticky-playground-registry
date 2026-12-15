#include "pip/state/journal.h"

#include <algorithm>
#include <cmath>

#include "cJSON.h"

namespace pip::state {
namespace {

bool whole(const cJSON *item, double low, double high, double &out)
{
    if (!cJSON_IsNumber(item) || item->valuedouble < low || item->valuedouble > high ||
        item->valuedouble != std::floor(item->valuedouble)) {
        return false;
    }
    out = item->valuedouble;
    return true;
}

}  // namespace

void add_event(Journal &journal, const Event &event)
{
    journal.events.push_back(event);
    if (journal.events.size() > Journal::kMaxEvents) {
        journal.events.erase(journal.events.begin(),
                             journal.events.begin() + static_cast<long>(journal.events.size() - Journal::kMaxEvents));
    }
}

bool has_event(const Journal &journal, EventKind kind)
{
    return std::any_of(journal.events.begin(), journal.events.end(),
                       [kind](const Event &event) { return event.kind == kind; });
}

// {"v":1,"seq":N,"e":[[at,kind,value,extra],...]}: compact, since it's kept.
std::string to_json(const Journal &journal)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", 1);
    cJSON_AddNumberToObject(root, "seq", journal.seq);
    cJSON *events = cJSON_AddArrayToObject(root, "e");
    for (const Event &event : journal.events) {
        cJSON *item = cJSON_CreateArray();
        cJSON_AddItemToArray(item, cJSON_CreateNumber(static_cast<double>(event.at)));
        cJSON_AddItemToArray(item, cJSON_CreateNumber(static_cast<int>(event.kind)));
        cJSON_AddItemToArray(item, cJSON_CreateNumber(event.value));
        cJSON_AddItemToArray(item, cJSON_CreateNumber(event.extra));
        cJSON_AddItemToArray(events, item);
    }
    char *text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

bool from_json(const std::string &json, Journal &out)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    const cJSON *events = cJSON_GetObjectItemCaseSensitive(root, "e");
    double version = 0;
    double seq = 0;
    bool ok = whole(cJSON_GetObjectItemCaseSensitive(root, "v"), 1, 1, version) &&
              whole(cJSON_GetObjectItemCaseSensitive(root, "seq"), 0, 4294967295.0, seq) && cJSON_IsArray(events) &&
              cJSON_GetArraySize(events) <= static_cast<int>(Journal::kMaxEvents);
    Journal journal;
    journal.seq = static_cast<uint32_t>(seq);
    const cJSON *item = nullptr;
    cJSON_ArrayForEach(item, events)
    {
        double at = 0;
        double kind = 0;
        double value = 0;
        double extra = 0;
        if (!ok || !cJSON_IsArray(item) || cJSON_GetArraySize(item) != 4 ||
            !whole(cJSON_GetArrayItem(item, 0), 0, 1e12, at) ||
            !whole(cJSON_GetArrayItem(item, 1), 0, kEventKinds - 1, kind) ||
            !whole(cJSON_GetArrayItem(item, 2), -1e9, 1e9, value) ||
            !whole(cJSON_GetArrayItem(item, 3), -1e9, 1e9, extra)) {
            ok = false;
            break;
        }
        journal.events.push_back({static_cast<int64_t>(at), static_cast<EventKind>(static_cast<int>(kind)),
                                  static_cast<int32_t>(value), static_cast<int32_t>(extra)});
    }
    cJSON_Delete(root);
    if (ok) {
        out = std::move(journal);
    }
    return ok;
}

int load_newest(const std::vector<std::string> &copies, Journal &out)
{
    int best = -1;
    Journal newest;
    for (size_t i = 0; i < copies.size(); ++i) {
        Journal candidate;
        if (!copies[i].empty() && from_json(copies[i], candidate) && (best < 0 || candidate.seq > newest.seq)) {
            best = static_cast<int>(i);
            newest = std::move(candidate);
        }
    }
    if (best >= 0) {
        out = std::move(newest);
    }
    return best;
}

}  // namespace pip::state
