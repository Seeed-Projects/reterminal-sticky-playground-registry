// The Wi-Fi driver and the station, with the configuration kept in RAM: Pip
// stores the details itself, encrypted (credentials.cpp).
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "internal.h"
#include "pip/net/wire.h"

namespace pip::net {
namespace {

constexpr uint8_t kHotspotChannel = 6;
constexpr EventBits_t kGotIp = BIT0;
constexpr EventBits_t kDropped = BIT1;

EventGroupHandle_t s_events = nullptr;
volatile int s_reason = 0;
bool s_initialised = false;
bool s_running = false;

void on_event(void *, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_reason = static_cast<wifi_event_sta_disconnected_t *>(data)->reason;
        xEventGroupClearBits(s_events, kGotIp);
        xEventGroupSetBits(s_events, kDropped);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(s_events, kGotIp);
    }
}

void initialise()
{
    // The driver logs network names and the board's address at info level;
    // Pip's logs carry neither.
    for (const char *tag : {"wifi", "wifi_init", "net80211", "pp", "esp_netif_handlers", "esp_netif_lwip"}) {
        esp_log_level_set(tag, ESP_LOG_WARN);
    }
    ESP_ERROR_CHECK(esp_netif_init());
    const esp_err_t loop = esp_event_loop_create_default();
    if (loop != ESP_OK && loop != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(loop);
    }
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = 0;
    ESP_ERROR_CHECK(esp_wifi_init(&config));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    s_events = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_event, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, nullptr));
    s_initialised = true;
}

}  // namespace

void link_start()
{
    if (!s_initialised) {
        initialise();
    }
    if (!s_running) {
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_start());
        s_running = true;
    }
}

void link_listen_mode()
{
    if (!s_initialised) {
        initialise();
    }
    link_stop();
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_NULL));
    ESP_ERROR_CHECK(esp_wifi_start());
    s_running = true;
}

void link_stop()
{
    if (s_running) {
        esp_wifi_disconnect();
        esp_wifi_stop();
        s_running = false;
        xEventGroupClearBits(s_events, kGotIp | kDropped);
    }
}

bool link_connect(const WifiDetails &wifi, uint32_t timeout_ms, const volatile bool *abort, uint32_t &took_ms,
                  int &reason)
{
    wifi_config_t config = {};
    std::memcpy(config.sta.ssid, wifi.ssid, strnlen(wifi.ssid, sizeof(config.sta.ssid)));
    std::memcpy(config.sta.password, wifi.password, strnlen(wifi.password, sizeof(config.sta.password)));
    config.sta.threshold.authmode = wifi.password[0] != '\0' ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    config.sta.pmf_cfg.capable = true;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(100));  // lets a disconnect event from an earlier link pass
    const esp_err_t result = esp_wifi_set_config(WIFI_IF_STA, &config);
    wipe(&config, sizeof(config));
    reason = 0;
    if (result != ESP_OK) {
        reason = -1;
        return false;
    }
    const int64_t start = esp_timer_get_time();
    const int64_t deadline = start + static_cast<int64_t>(timeout_ms) * 1000;
    auto aborted = [&] { return abort != nullptr && *abort; };
    // A failed association is retried until the deadline: the first attempt
    // after a mode change sometimes misses.
    while (esp_timer_get_time() < deadline && !aborted()) {
        xEventGroupClearBits(s_events, kGotIp | kDropped);
        s_reason = 0;
        esp_wifi_connect();
        EventBits_t bits = 0;
        while (bits == 0 && esp_timer_get_time() < deadline && !aborted()) {
            bits = xEventGroupWaitBits(s_events, kGotIp | kDropped, pdFALSE, pdFALSE, pdMS_TO_TICKS(250));
        }
        if (bits & kGotIp) {
            took_ms = static_cast<uint32_t>((esp_timer_get_time() - start) / 1000);
            return true;
        }
        if (bits & kDropped) {
            reason = s_reason;
        }
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    esp_wifi_disconnect();
    took_ms = static_cast<uint32_t>((esp_timer_get_time() - start) / 1000);
    return false;
}

void link_disconnect()
{
    xEventGroupClearBits(s_events, kDropped);
    if (esp_wifi_disconnect() == ESP_OK) {
        xEventGroupWaitBits(s_events, kDropped, pdFALSE, pdFALSE, pdMS_TO_TICKS(3000));
    }
}

bool link_connected()
{
    return s_events != nullptr && (xEventGroupGetBits(s_events) & kGotIp) != 0;
}

void link_address(char *out, size_t size)
{
    out[0] = '\0';
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info = {};
    if (sta != nullptr && esp_netif_get_ip_info(sta, &info) == ESP_OK && info.ip.addr != 0) {
        esp_ip4addr_ntoa(&info.ip, out, static_cast<int>(size));
    }
}

void link_hotspot(bool on, const char *name, const char *passphrase)
{
    if (!on) {
        esp_wifi_set_mode(WIFI_MODE_STA);
        return;
    }
    wifi_config_t ap = {};
    std::memcpy(ap.ap.ssid, name, std::strlen(name));
    ap.ap.ssid_len = static_cast<uint8_t>(std::strlen(name));
    std::memcpy(ap.ap.password, passphrase, std::strlen(passphrase));
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
    ap.ap.channel = kHotspotChannel;
    ap.ap.max_connection = 2;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
    wipe(&ap, sizeof(ap));
}

namespace {

Security security_of(wifi_auth_mode_t mode)
{
    switch (mode) {
    case WIFI_AUTH_OPEN:
        return Security::Open;
    case WIFI_AUTH_WEP:
        return Security::Wep;
    case WIFI_AUTH_WPA_PSK:
        return Security::Wpa;
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK:
        return Security::Wpa2;
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA3_EXT_PSK:
    case WIFI_AUTH_WPA3_EXT_PSK_MIXED_MODE:
        return Security::Wpa3;
    case WIFI_AUTH_WPA2_WPA3_PSK:
        return Security::Wpa2Wpa3;
    case WIFI_AUTH_ENTERPRISE:
    case WIFI_AUTH_WPA3_ENT_192:
    case WIFI_AUTH_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA2_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA_ENTERPRISE:
        return Security::Enterprise;
    default:
        return Security::Other;
    }
}

}  // namespace

int link_scan(Network *out, int max)
{
    wifi_scan_config_t config = {};
    config.show_hidden = true;
    config.scan_type = WIFI_SCAN_TYPE_ACTIVE;
    if (esp_wifi_scan_start(&config, true) != ESP_OK) {
        return -1;
    }
    uint16_t found = 0;
    esp_wifi_scan_get_ap_num(&found);
    uint16_t count = std::min<uint16_t>(found, 64);
    std::vector<wifi_ap_record_t> records(count);
    if (count == 0 || esp_wifi_scan_get_ap_records(&count, records.data()) != ESP_OK) {
        esp_wifi_clear_ap_list();
        count = 0;
    }
    records.resize(count);
    std::sort(records.begin(), records.end(),
              [](const wifi_ap_record_t &a, const wifi_ap_record_t &b) { return a.rssi > b.rssi; });
    for (int i = 0; i < static_cast<int>(records.size()) && i < max; ++i) {
        const wifi_ap_record_t &r = records[i];
        Network &n = out[i];
        n = Network();
        std::snprintf(n.ssid, sizeof(n.ssid), "%.*s", static_cast<int>(strnlen(reinterpret_cast<const char *>(r.ssid), 32)),
                      reinterpret_cast<const char *>(r.ssid));
        std::memcpy(n.bssid, r.bssid, sizeof(n.bssid));
        n.channel = r.primary;
        n.rssi = r.rssi;
        n.security = security_of(r.authmode);
    }
    return found;
}

bool link_signal(int8_t &rssi, uint8_t &channel)
{
    wifi_ap_record_t info = {};
    if (esp_wifi_sta_get_ap_info(&info) != ESP_OK) {
        return false;
    }
    rssi = info.rssi;
    channel = info.primary;
    return true;
}

void link_details(char *gateway, char *dns, size_t size)
{
    gateway[0] = '\0';
    dns[0] = '\0';
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info = {};
    if (sta != nullptr && esp_netif_get_ip_info(sta, &info) == ESP_OK && info.gw.addr != 0) {
        esp_ip4addr_ntoa(&info.gw, gateway, static_cast<int>(size));
    }
    esp_netif_dns_info_t server = {};
    if (sta != nullptr && esp_netif_get_dns_info(sta, ESP_NETIF_DNS_MAIN, &server) == ESP_OK &&
        server.ip.type == ESP_IPADDR_TYPE_V4 && server.ip.u_addr.ip4.addr != 0) {
        esp_ip4addr_ntoa(&server.ip.u_addr.ip4, dns, static_cast<int>(size));
    }
}

const char *link_reason_text(int reason)
{
    switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
        return "the network wasn't found";
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_MIC_FAILURE:
        return "the password was rejected";
    case 0:
        return "it timed out";
    default:
        return "it was refused";
    }
}

}  // namespace pip::net
