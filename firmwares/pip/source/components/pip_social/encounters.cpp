#include "pip/social/encounters.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "cJSON.h"

namespace pip::social {
namespace {

constexpr int kVersion = 1;

// 64-bit ids are stored as 16 hex digits: a JSON number (double) would lose the
// low bits of a random id.
void id_to_hex(uint64_t id, char out[17])
{
    std::snprintf(out, 17, "%016llx", static_cast<unsigned long long>(id));
}

uint64_t hex_to_id(const char *text)
{
    uint64_t id = 0;
    if (text == nullptr) {
        return 0;
    }
    std::sscanf(text, "%16llx", reinterpret_cast<unsigned long long *>(&id));
    return id;
}

Mutual mutual_from_int(int value)
{
    switch (value) {
    case 1:
        return Mutual::No;
    case 2:
        return Mutual::Yes;
    default:
        return Mutual::Unknown;
    }
}

}  // namespace

const Encounter *Encounters::find(PeerKind kind, uint64_t peer_id) const
{
    for (const Encounter &e : items_) {
        if (e.kind == kind && e.peer_id == peer_id) {
            return &e;
        }
    }
    return nullptr;
}

size_t Encounters::mutual_count() const
{
    size_t n = 0;
    for (const Encounter &e : items_) {
        if (e.mutual == Mutual::Yes) {
            ++n;
        }
    }
    return n;
}

void Encounters::sort_newest_first()
{
    std::stable_sort(items_.begin(), items_.end(),
                     [](const Encounter &a, const Encounter &b) { return a.last_seen > b.last_seen; });
}

bool Encounters::note(PeerKind kind, uint64_t peer_id, const std::string &name, int8_t rssi, int64_t now)
{
    for (Encounter &e : items_) {
        if (e.kind == kind && e.peer_id == peer_id) {
            e.last_seen = now;
            if (e.count < UINT32_MAX) {
                ++e.count;
            }
            if (rssi > e.best_rssi) {
                e.best_rssi = rssi;
            }
            if (!name.empty()) {
                e.name = name;
            }
            sort_newest_first();
            return false;
        }
    }

    Encounter fresh;
    fresh.kind = kind;
    fresh.peer_id = peer_id;
    fresh.name = name;
    fresh.first_seen = now;
    fresh.last_seen = now;
    fresh.count = 1;
    fresh.best_rssi = rssi;
    fresh.mutual = Mutual::Unknown;

    if (items_.size() >= kMax) {
        // Evict the least-recently-seen record (last, since we keep sorted).
        auto oldest = std::min_element(
            items_.begin(), items_.end(),
            [](const Encounter &a, const Encounter &b) { return a.last_seen < b.last_seen; });
        if (oldest != items_.end() && oldest->last_seen <= now) {
            *oldest = fresh;
            sort_newest_first();
            return true;
        }
        // Everything stored is newer than this sighting: drop it.
        return true;
    }

    items_.push_back(fresh);
    sort_newest_first();
    return true;
}

void Encounters::set_mutual(PeerKind kind, uint64_t peer_id, Mutual mutual)
{
    for (Encounter &e : items_) {
        if (e.kind == kind && e.peer_id == peer_id) {
            e.mutual = mutual;
            return;
        }
    }
}

std::string Encounters::to_json() const
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", kVersion);
    cJSON *list = cJSON_AddArrayToObject(root, "items");
    for (const Encounter &e : items_) {
        cJSON *node = cJSON_CreateObject();
        cJSON_AddNumberToObject(node, "kind", static_cast<int>(e.kind));
        char hex[17];
        id_to_hex(e.peer_id, hex);
        cJSON_AddStringToObject(node, "id", hex);
        if (!e.name.empty()) {
            cJSON_AddStringToObject(node, "name", e.name.c_str());
        }
        cJSON_AddNumberToObject(node, "first", static_cast<double>(e.first_seen));
        cJSON_AddNumberToObject(node, "last", static_cast<double>(e.last_seen));
        cJSON_AddNumberToObject(node, "count", static_cast<double>(e.count));
        cJSON_AddNumberToObject(node, "rssi", e.best_rssi);
        cJSON_AddNumberToObject(node, "mutual", static_cast<int>(e.mutual));
        cJSON_AddItemToArray(list, node);
    }
    char *text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

bool Encounters::from_json(const char *text)
{
    if (text == nullptr) {
        return false;
    }
    cJSON *root = cJSON_Parse(text);
    if (root == nullptr || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return false;
    }
    items_.clear();
    cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "items");
    if (cJSON_IsArray(list)) {
        cJSON *node = nullptr;
        cJSON_ArrayForEach(node, list)
        {
            if (!cJSON_IsObject(node) || items_.size() >= kMax) {
                continue;
            }
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(node, "id");
            if (!cJSON_IsString(id)) {
                continue;
            }
            Encounter e;
            const cJSON *kind = cJSON_GetObjectItemCaseSensitive(node, "kind");
            e.kind = cJSON_IsNumber(kind) && kind->valueint == 1 ? PeerKind::Pwnagotchi : PeerKind::Pip;
            e.peer_id = hex_to_id(id->valuestring);
            const cJSON *name = cJSON_GetObjectItemCaseSensitive(node, "name");
            if (cJSON_IsString(name) && name->valuestring != nullptr) {
                e.name = name->valuestring;
            }
            const cJSON *first = cJSON_GetObjectItemCaseSensitive(node, "first");
            const cJSON *last = cJSON_GetObjectItemCaseSensitive(node, "last");
            const cJSON *count = cJSON_GetObjectItemCaseSensitive(node, "count");
            const cJSON *rssi = cJSON_GetObjectItemCaseSensitive(node, "rssi");
            const cJSON *mutual = cJSON_GetObjectItemCaseSensitive(node, "mutual");
            if (cJSON_IsNumber(first)) {
                e.first_seen = static_cast<int64_t>(first->valuedouble);
            }
            if (cJSON_IsNumber(last)) {
                e.last_seen = static_cast<int64_t>(last->valuedouble);
            }
            if (cJSON_IsNumber(count) && count->valuedouble > 0) {
                e.count = static_cast<uint32_t>(count->valuedouble);
            }
            if (cJSON_IsNumber(rssi)) {
                int r = rssi->valueint;
                e.best_rssi = static_cast<int8_t>(std::clamp(r, -128, 127));
            }
            e.mutual = mutual_from_int(cJSON_IsNumber(mutual) ? mutual->valueint : 0);
            items_.push_back(e);
        }
    }
    cJSON_Delete(root);
    sort_newest_first();
    return true;
}

}  // namespace pip::social
