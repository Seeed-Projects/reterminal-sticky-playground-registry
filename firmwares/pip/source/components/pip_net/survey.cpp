// The survey's plain-data helpers (pip/net/survey.h). Host-buildable, like
// wire.cpp; host/CMakeLists.txt builds it too.
#include "pip/net/survey.h"

#include <algorithm>
#include <cmath>

#include "cJSON.h"

namespace pip::net {

const char *security_name(Security security)
{
    switch (security) {
    case Security::Open:
        return "open";
    case Security::Wep:
        return "WEP";
    case Security::Wpa:
        return "WPA";
    case Security::Wpa2:
        return "WPA2";
    case Security::Wpa3:
        return "WPA3";
    case Security::Wpa2Wpa3:
        return "WPA2/3";
    case Security::Enterprise:
        return "enterprise";
    case Security::Other:
        break;
    }
    return "other";
}

int signal_bars(int rssi)
{
    return rssi >= -55 ? 4 : rssi >= -65 ? 3 : rssi >= -75 ? 2 : rssi >= -85 ? 1 : 0;
}

const char *signal_word(int rssi)
{
    static constexpr const char *kWords[] = {"very weak", "weak", "fair", "good", "excellent"};
    return kWords[signal_bars(rssi)];
}

const char *step_name(Step step)
{
    switch (step) {
    case Step::Join:
        return "Join";
    case Step::Address:
        return "Address";
    case Step::Names:
        return "Names";
    case Step::Router:
        return "Router";
    case Step::Internet:
        return "Internet";
    case Step::SignIn:
        return "Sign-in";
    case Step::Count:
        break;
    }
    return "?";
}

uint32_t Seen::hash(const uint8_t bssid[6]) const
{
    uint32_t h = 2166136261u;  // FNV-1a over the salt, then the address
    for (int i = 0; i < 4; ++i) {
        h = (h ^ ((salt_ >> (8 * i)) & 0xFF)) * 16777619u;
    }
    for (int i = 0; i < 6; ++i) {
        h = (h ^ bssid[i]) * 16777619u;
    }
    return h;
}

bool Seen::known(const uint8_t bssid[6]) const
{
    return std::find(hashes_.begin(), hashes_.end(), hash(bssid)) != hashes_.end();
}

bool Seen::meet(const uint8_t bssid[6])
{
    if (known(bssid)) {
        return false;
    }
    hashes_.push_back(hash(bssid));
    if (hashes_.size() > kMax) {
        hashes_.erase(hashes_.begin());
    }
    ++total_;
    return true;
}

std::string Seen::to_json() const
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", 1);
    cJSON_AddNumberToObject(root, "salt", salt_);
    cJSON_AddNumberToObject(root, "total", total_);
    cJSON *list = cJSON_AddArrayToObject(root, "h");
    for (uint32_t h : hashes_) {
        cJSON_AddItemToArray(list, cJSON_CreateNumber(h));
    }
    char *text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

bool Seen::from_json(const std::string &json)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    const auto whole = [](const cJSON *item, double &out) {
        if (!cJSON_IsNumber(item) || item->valuedouble < 0 || item->valuedouble > 4294967295.0 ||
            item->valuedouble != std::floor(item->valuedouble)) {
            return false;
        }
        out = item->valuedouble;
        return true;
    };
    double version = 0;
    double salt = 0;
    double total = 0;
    const cJSON *list = cJSON_GetObjectItemCaseSensitive(root, "h");
    bool ok = whole(cJSON_GetObjectItemCaseSensitive(root, "v"), version) && version == 1 &&
              whole(cJSON_GetObjectItemCaseSensitive(root, "salt"), salt) &&
              whole(cJSON_GetObjectItemCaseSensitive(root, "total"), total) && cJSON_IsArray(list) &&
              cJSON_GetArraySize(list) <= static_cast<int>(kMax);
    std::vector<uint32_t> hashes;
    const cJSON *item = nullptr;
    cJSON_ArrayForEach(item, list)
    {
        double value = 0;
        if (!ok || !whole(item, value)) {
            ok = false;
            break;
        }
        hashes.push_back(static_cast<uint32_t>(value));
    }
    cJSON_Delete(root);
    if (!ok || total < hashes.size()) {
        return false;
    }
    salt_ = static_cast<uint32_t>(salt);
    total_ = static_cast<uint32_t>(total);
    hashes_ = std::move(hashes);
    return true;
}

}  // namespace pip::net
