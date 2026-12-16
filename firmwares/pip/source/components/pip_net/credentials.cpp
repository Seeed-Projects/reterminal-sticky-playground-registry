// The Wi-Fi details and the transcription key, in the default nvs partition,
// encrypted with keys derived through the HMAC peripheral from the key in
// eFuse BLOCK_KEY5 (plan §3.15). Up to kMaxNetworks networks: slot 0 keeps
// the Phase 2 spikes' key names (spikes/components/spike_setup), so details
// saved by a spike carry over; slots 1-3 add a digit.
#include <algorithm>
#include <cstdio>
#include <cstring>

#include "esp_efuse.h"
#include "esp_log.h"
#include "internal.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "pip/net/wire.h"

namespace pip::net {
namespace {

constexpr char kTag[] = "net";
constexpr char kSecrets[] = "secrets";
constexpr char kSettings[] = "net";
constexpr char kEnv[] = "env";
constexpr esp_efuse_block_t kHmacBlock = EFUSE_BLK_KEY5;

bool get(nvs_handle_t handle, const char *name, char *out, size_t size)
{
    size_t length = size;
    return nvs_get_str(handle, name, out, &length) == ESP_OK;
}

esp_err_t commit_and_close(nvs_handle_t handle, esp_err_t result)
{
    if (result == ESP_OK) {
        result = nvs_commit(handle);
    }
    nvs_close(handle);
    return result;
}

// Opening the encrypted store on a unit without the HMAC key makes ESP-IDF
// burn one (permanent), so the store opens at boot only where the key
// already exists, and otherwise at the first deliberate save (the user's
// choice for release, 2026-12-15). Until then reads find nothing.
bool s_open = false;

bool key_burned()
{
#if PIP_FIRST_SAVE_TEST
    // Test build: boot as a unit without a key would, though this one has
    // it. The first save opens the real store; nothing is erased or burned.
    static bool pretended = false;
    if (!pretended) {
        pretended = true;
        return false;
    }
#endif
    return esp_efuse_get_key_purpose(kHmacBlock) == ESP_EFUSE_KEY_PURPOSE_HMAC_UP;
}

// Opens the store, the first time on a unit erasing the plain-text nvs
// partition and letting ESP-IDF burn the HMAC key into BLOCK_KEY5.
esp_err_t store_open()
{
    if (s_open) {
        return ESP_OK;
    }
    if (esp_efuse_get_key_purpose(kHmacBlock) != ESP_EFUSE_KEY_PURPOSE_HMAC_UP) {
        if (!esp_efuse_key_block_unused(kHmacBlock)) {
            ESP_LOGE(kTag, "eFuse BLOCK_KEY5 holds something else (purpose %d); leaving it alone",
                     static_cast<int>(esp_efuse_get_key_purpose(kHmacBlock)));
            return ESP_ERR_INVALID_STATE;
        }
        // First encrypted init on this unit: the partition may still hold
        // earlier firmware's plain-text data (§3.15). nvs_flash_init() then
        // burns the HMAC key.
        ESP_LOGW(kTag, "first save: erasing the plain-text nvs partition, then ESP-IDF burns a new key into "
                       "BLOCK_KEY5 (permanent)");
        const esp_err_t erased = nvs_flash_erase();
        if (erased != ESP_OK) {
            ESP_LOGE(kTag, "erasing nvs failed: %s", esp_err_to_name(erased));
            return erased;
        }
    }
    esp_err_t result = nvs_flash_init();
    if (result == ESP_ERR_NVS_NO_FREE_PAGES || result == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(kTag, "nvs unreadable (%s); erasing it, so saved details are gone", esp_err_to_name(result));
        nvs_flash_erase();
        result = nvs_flash_init();
    }
    if (result != ESP_OK) {
        ESP_LOGE(kTag, "opening the encrypted nvs failed: %s", esp_err_to_name(result));
        return result;
    }
    s_open = true;
    return ESP_OK;
}

// For a deliberate save: opens the store first if need be.
esp_err_t open_to_save(const char *space, nvs_handle_t &handle)
{
    const esp_err_t opened = store_open();
    return opened == ESP_OK ? nvs_open(space, NVS_READWRITE, &handle) : opened;
}

// For a write that only follows something saved (when a network was last
// used, the last sync, the units): never opens the store, so never burns.
esp_err_t open_if_open(const char *space, nvs_handle_t &handle)
{
    return s_open ? nvs_open(space, NVS_READWRITE, &handle) : ESP_ERR_NVS_NOT_INITIALIZED;
}

}  // namespace

esp_err_t store_init()
{
    if (key_burned()) {
        return store_open();
    }
    if (esp_efuse_get_key_purpose(kHmacBlock) != ESP_EFUSE_KEY_PURPOSE_HMAC_UP &&
        !esp_efuse_key_block_unused(kHmacBlock)) {
        ESP_LOGE(kTag, "eFuse BLOCK_KEY5 holds something else (purpose %d); leaving it alone",
                 static_cast<int>(esp_efuse_get_key_purpose(kHmacBlock)));
        return ESP_ERR_INVALID_STATE;
    }
    ESP_LOGI(kTag, "encrypted storage: nothing saved yet; it opens, and makes its key, at the first save");
    return ESP_OK;
}

bool store_is_open()
{
    return s_open;
}

void slot_keys(int slot, char *ssid, char *pass)
{
    if (slot == 0) {
        std::snprintf(ssid, 16, "wifi_ssid");
        std::snprintf(pass, 16, "wifi_pass");
    } else {
        std::snprintf(ssid, 16, "wifi_ssid%d", slot);
        std::snprintf(pass, 16, "wifi_pass%d", slot);
    }
}

bool store_load_network(int slot, WifiDetails &out)
{
    std::memset(&out, 0, sizeof(out));
    nvs_handle_t handle = 0;
    if (slot < 0 || slot >= kMaxNetworks || nvs_open(kSecrets, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    char ssid_key[16];
    char pass_key[16];
    slot_keys(slot, ssid_key, pass_key);
    const bool ok = get(handle, ssid_key, out.ssid, sizeof(out.ssid)) &&
                    get(handle, pass_key, out.password, sizeof(out.password)) && out.ssid[0] != '\0';
    nvs_close(handle);
    if (!ok) {
        wipe(&out, sizeof(out));
    }
    return ok;
}

int store_network_names(char (&names)[kMaxNetworks][33])
{
    int count = 0;
    for (int slot = 0; slot < kMaxNetworks; ++slot) {
        WifiDetails wifi;
        names[slot][0] = '\0';
        if (store_load_network(slot, wifi)) {
            std::snprintf(names[slot], sizeof(names[slot]), "%s", wifi.ssid);
            ++count;
        }
        wipe(&wifi, sizeof(wifi));
    }
    return count;
}

bool store_has_wifi()
{
    char names[kMaxNetworks][33];
    return store_network_names(names) > 0;
}

uint32_t store_network_used(int slot)
{
    nvs_handle_t handle = 0;
    uint32_t used = 0;
    char key[8];
    std::snprintf(key, sizeof(key), "used%d", slot);
    if (nvs_open(kSettings, NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u32(handle, key, &used);
        nvs_close(handle);
    }
    return used;
}

void store_mark_used(int slot)
{
    uint32_t newest = 0;
    for (int other = 0; other < kMaxNetworks; ++other) {
        newest = std::max(newest, store_network_used(other));
    }
    nvs_handle_t handle = 0;
    char key[8];
    std::snprintf(key, sizeof(key), "used%d", slot);
    if (open_if_open(kSettings, handle) == ESP_OK) {
        commit_and_close(handle, nvs_set_u32(handle, key, newest + 1));
    }
}

esp_err_t store_add_wifi(const WifiDetails &wifi, int &slot)
{
    // The same name replaces its slot; otherwise the first free one, otherwise
    // the network joined longest ago.
    char names[kMaxNetworks][33];
    store_network_names(names);
    slot = -1;
    for (int i = 0; i < kMaxNetworks && slot < 0; ++i) {
        if (std::strcmp(names[i], wifi.ssid) == 0) {
            slot = i;
        }
    }
    for (int i = 0; i < kMaxNetworks && slot < 0; ++i) {
        if (names[i][0] == '\0') {
            slot = i;
        }
    }
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < kMaxNetworks; ++i) {
            if (store_network_used(i) < store_network_used(slot)) {
                slot = i;
            }
        }
    }
    nvs_handle_t handle = 0;
    esp_err_t result = open_to_save(kSecrets, handle);
    if (result != ESP_OK) {
        return result;
    }
    char ssid_key[16];
    char pass_key[16];
    slot_keys(slot, ssid_key, pass_key);
    result = nvs_set_str(handle, ssid_key, wifi.ssid);
    if (result == ESP_OK) {
        result = nvs_set_str(handle, pass_key, wifi.password);
    }
    result = commit_and_close(handle, result);
    if (result == ESP_OK) {
        store_mark_used(slot);
    }
    return result;
}

esp_err_t store_forget_network(int slot)
{
    nvs_handle_t handle = 0;
    if (slot < 0 || slot >= kMaxNetworks) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_open) {
        return ESP_OK;  // nothing saved, so nothing to forget
    }
    esp_err_t result = nvs_open(kSecrets, NVS_READWRITE, &handle);
    if (result != ESP_OK) {
        return result;
    }
    char ssid_key[16];
    char pass_key[16];
    slot_keys(slot, ssid_key, pass_key);
    result = nvs_erase_key(handle, ssid_key);
    const esp_err_t pass = nvs_erase_key(handle, pass_key);
    if (result == ESP_OK || result == ESP_ERR_NVS_NOT_FOUND) {
        result = pass == ESP_ERR_NVS_NOT_FOUND ? ESP_OK : pass;
    }
    return commit_and_close(handle, result);
}

bool store_load_key(char *out, size_t size)
{
    out[0] = '\0';
    nvs_handle_t handle = 0;
    if (nvs_open(kSecrets, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    const bool ok = get(handle, "openai_key", out, size) && out[0] != '\0';
    nvs_close(handle);
    if (!ok) {
        wipe(out, size);
    }
    return ok;
}

esp_err_t store_save_key(const char *key)
{
    nvs_handle_t handle = 0;
    esp_err_t result = open_to_save(kSecrets, handle);
    if (result != ESP_OK) {
        return result;
    }
    return commit_and_close(handle, nvs_set_str(handle, "openai_key", key));
}

bool store_load_service(char *base, size_t size)
{
    base[0] = '\0';
    nvs_handle_t handle = 0;
    if (nvs_open(kSecrets, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    const bool ok = get(handle, "voice_url", base, size) && base[0] != '\0';
    nvs_close(handle);
    return ok;
}

esp_err_t store_save_service(const char *base)
{
    nvs_handle_t handle = 0;
    esp_err_t result = open_to_save(kSecrets, handle);
    if (result != ESP_OK) {
        return result;
    }
    return commit_and_close(handle, nvs_set_str(handle, "voice_url", base));
}

esp_err_t store_forget()
{
    if (!s_open) {
        return ESP_OK;  // nothing saved, so nothing to forget
    }
    nvs_handle_t handle = 0;
    esp_err_t result = nvs_open(kSecrets, NVS_READWRITE, &handle);
    if (result != ESP_OK) {
        return result;
    }
    return commit_and_close(handle, nvs_erase_all(handle));
}

int64_t store_synced_at()
{
    nvs_handle_t handle = 0;
    int64_t epoch = 0;
    if (nvs_open(kSettings, NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_i64(handle, "synced_at", &epoch);
        nvs_close(handle);
    }
    return epoch;
}

void store_set_synced_at(int64_t epoch)
{
    nvs_handle_t handle = 0;
    if (open_if_open(kSettings, handle) == ESP_OK) {
        commit_and_close(handle, nvs_set_i64(handle, "synced_at", epoch));
    }
}

bool store_load_place(char *label, size_t size, double &latitude, double &longitude)
{
    label[0] = '\0';
    nvs_handle_t handle = 0;
    if (nvs_open(kEnv, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    char lat[24];
    char lon[24];
    const bool ok = get(handle, "place", label, size) && get(handle, "lat", lat, sizeof(lat)) &&
                    get(handle, "lon", lon, sizeof(lon)) && std::sscanf(lat, "%lf", &latitude) == 1 &&
                    std::sscanf(lon, "%lf", &longitude) == 1;
    nvs_close(handle);
    if (!ok) {
        label[0] = '\0';
    }
    return ok;
}

esp_err_t store_save_place(const char *label, double latitude, double longitude)
{
    nvs_handle_t handle = 0;
    esp_err_t result = open_to_save(kEnv, handle);
    if (result != ESP_OK) {
        return result;
    }
    char lat[24];
    char lon[24];
    std::snprintf(lat, sizeof(lat), "%.4f", latitude);
    std::snprintf(lon, sizeof(lon), "%.4f", longitude);
    result = nvs_set_str(handle, "place", label);
    if (result == ESP_OK) {
        result = nvs_set_str(handle, "lat", lat);
    }
    if (result == ESP_OK) {
        result = nvs_set_str(handle, "lon", lon);
    }
    return commit_and_close(handle, result);
}

bool store_load_zone(char *name, size_t name_size, char *rule, size_t rule_size, bool &twelve_hour)
{
    name[0] = '\0';
    rule[0] = '\0';
    twelve_hour = false;
    nvs_handle_t handle = 0;
    if (nvs_open(kEnv, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    uint8_t twelve = 0;
    const bool ok = get(handle, "tz_name", name, name_size) && get(handle, "tz_rule", rule, rule_size);
    nvs_get_u8(handle, "tz_12h", &twelve);
    nvs_close(handle);
    if (!ok) {
        name[0] = '\0';
        rule[0] = '\0';
        return false;
    }
    twelve_hour = twelve != 0;
    return true;
}

esp_err_t store_save_zone(const char *name, const char *rule, bool twelve_hour)
{
    nvs_handle_t handle = 0;
    esp_err_t result = open_to_save(kEnv, handle);
    if (result != ESP_OK) {
        return result;
    }
    result = nvs_set_str(handle, "tz_name", name);
    if (result == ESP_OK) {
        result = nvs_set_str(handle, "tz_rule", rule);
    }
    if (result == ESP_OK) {
        result = nvs_set_u8(handle, "tz_12h", twelve_hour ? 1 : 0);
    }
    return commit_and_close(handle, result);
}

void store_load_birthday(int &month, int &day)
{
    month = 0;
    day = 0;
    nvs_handle_t handle = 0;
    if (nvs_open(kEnv, NVS_READONLY, &handle) != ESP_OK) {
        return;
    }
    uint8_t m = 0;
    uint8_t d = 0;
    const bool ok = nvs_get_u8(handle, "bd_month", &m) == ESP_OK && nvs_get_u8(handle, "bd_day", &d) == ESP_OK;
    nvs_close(handle);
    if (ok && check_birthday(m, d)) {
        month = m;
        day = d;
    }
}

esp_err_t store_save_birthday(int month, int day)
{
    if (month == 0 && !store_is_open()) {
        return ESP_OK;  // clearing what was never saved
    }
    nvs_handle_t handle = 0;
    esp_err_t result = open_to_save(kEnv, handle);
    if (result != ESP_OK) {
        return result;
    }
    if (month == 0) {
        // Cleared: nothing of it stays behind.
        result = nvs_erase_key(handle, "bd_month");
        if (result == ESP_OK || result == ESP_ERR_NVS_NOT_FOUND) {
            result = nvs_erase_key(handle, "bd_day");
        }
        if (result == ESP_ERR_NVS_NOT_FOUND) {
            result = ESP_OK;
        }
    } else {
        result = nvs_set_u8(handle, "bd_month", static_cast<uint8_t>(month));
        if (result == ESP_OK) {
            result = nvs_set_u8(handle, "bd_day", static_cast<uint8_t>(day));
        }
    }
    return commit_and_close(handle, result);
}

bool store_fahrenheit()
{
    nvs_handle_t handle = 0;
    uint8_t value = 0;
    if (nvs_open(kEnv, NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "fahrenheit", &value);
        nvs_close(handle);
    }
    return value != 0;
}

void store_set_fahrenheit(bool fahrenheit)
{
    nvs_handle_t handle = 0;
    if (open_to_save(kEnv, handle) == ESP_OK) {
        commit_and_close(handle, nvs_set_u8(handle, "fahrenheit", fahrenheit ? 1 : 0));
    }
}

}  // namespace pip::net
