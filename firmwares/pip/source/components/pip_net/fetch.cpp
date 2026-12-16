// HTTPS GET with the certificate bundle; never an insecure fallback (§3.15).
#include <string>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "internal.h"

namespace pip::net {
namespace {

constexpr char kTag[] = "net";
constexpr int kTimeoutMs = 10000;

}  // namespace

bool https_get(const std::string &url, size_t max_bytes, std::string &body, int &status)
{
    body.clear();
    status = 0;
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = kTimeoutMs;
    config.buffer_size = 2048;
    config.user_agent = "Pip (reTerminal Sticky firmware)";
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) {
        return false;
    }
    bool ok = false;
    esp_err_t result = esp_http_client_open(client, 0);
    if (result == ESP_OK) {
        esp_http_client_fetch_headers(client);
        status = esp_http_client_get_status_code(client);
        char chunk[512];
        int n = 0;
        while ((n = esp_http_client_read(client, chunk, sizeof(chunk))) > 0) {
            if (body.size() + static_cast<size_t>(n) > max_bytes) {
                break;
            }
            body.append(chunk, static_cast<size_t>(n));
        }
        ok = n == 0 && status == 200;  // the whole body arrived
    } else {
        ESP_LOGW(kTag, "HTTPS request failed: %s", esp_err_to_name(result));
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);
    return ok;
}

}  // namespace pip::net
