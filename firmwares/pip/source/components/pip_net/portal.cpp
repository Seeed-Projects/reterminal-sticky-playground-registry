// The setup page on Pip's hotspot (plan §3.15), and a DNS responder that
// answers every name with the hotspot's address. Phones look up their
// connectivity-check hosts, reach this server, get redirected to the page and
// open it by themselves as a captive portal.
//
// The page takes a network's name and password (Pip keeps up to four; a name
// it already knows gets the new password), the PIN from Pip's screen and,
// optionally, the transcription service: the bridge's address and its token,
// or an OpenAI key. With a network saved, the Wi-Fi fields may stay empty to
// set transcription alone. It never sends any secret back: after a success
// it says "Wi-Fi connected" and, for a key, "ends in …abcd".
#include <cstdio>
#include <cstring>

#include "esp_http_server.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "internal.h"
#include "lwip/sockets.h"
#include "pip/net/wire.h"

namespace pip::net {
namespace {

constexpr char kTag[] = "net";
constexpr uint8_t kHotspotIp[4] = {192, 168, 4, 1};
constexpr char kPageUrl[] = "http://192.168.4.1/";
constexpr int kMaxBadPins = 5;
constexpr size_t kMaxBody = 1900;

SemaphoreHandle_t s_lock = nullptr;
httpd_handle_t s_server = nullptr;
char s_pin[8] = "";
int s_bad_pins = 0;
bool s_pin_reset = false;
bool s_key_saved = false;
bool s_wifi_saved = false;
SetupPhase s_phase = SetupPhase::Waiting;
char s_detail[120] = "";
char s_hint[12] = "";
bool s_submitted = false;
Submission s_pending;

TaskHandle_t s_dns_task = nullptr;
volatile bool s_dns_stop = false;

struct Lock {
    Lock() { xSemaphoreTake(s_lock, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(s_lock); }
};

constexpr char kPageHead[] =
    "<!doctype html><html><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>Pip setup</title>"
    "<style>body{font-family:system-ui,sans-serif;max-width:30em;margin:1em auto;padding:0 1em;line-height:1.4}"
    "label{display:block;margin-top:1em}input{width:100%;font-size:1.1em;padding:.4em;box-sizing:border-box}"
    "input[type=checkbox]{width:auto}h2{font-size:1.2em;margin-top:1.5em}"
    ".hint{font-size:.9em;margin:.2em 0 0}button{margin-top:1.5em;font-size:1.1em;padding:.5em 1.5em}</style>";

constexpr char kForm[] =
    "<h1>Pip setup</h1>%s"
    "<p>Pip joins this Wi-Fi to check the details, then keeps them encrypted and never shows them again. It "
    "remembers up to four networks; a name it already knows gets the new password.</p>"
    "<form method=\"post\" action=\"/save\" autocomplete=\"off\">"
    "<label>Wi-Fi name<input name=\"ssid\" maxlength=\"32\"%s autocapitalize=\"none\" "
    "autocorrect=\"off\" spellcheck=\"false\"></label>"
    "<label>Wi-Fi password<input name=\"pass\" type=\"password\" maxlength=\"63\"></label>%s"
    "<h2>Voice notes (optional)</h2>"
    "<p class=\"hint\">Pip sends voice notes to your own transcription bridge for their text.</p>"
    "<label>Bridge address<input name=\"service\" maxlength=\"95\" placeholder=\"http://192.168.1.10:8178\" "
    "autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\"></label>"
    "<label>Bridge token (or an OpenAI API key, with no address)<input id=\"k\" name=\"key\" type=\"password\" "
    "maxlength=\"199\" autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\"></label>"
    "<label class=\"hint\"><input type=\"checkbox\" onclick=\"k.type=this.checked?'text':'password'\"> Show it"
    "</label><p class=\"hint\">%s</p>"
    "<label>Setup PIN (on Pip's screen)<input name=\"pin\" inputmode=\"numeric\" maxlength=\"6\" required></label>"
    "<button>Save and connect</button></form>";

esp_err_t send_page(httpd_req_t *req, const char *body, bool refresh = false)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr_chunk(req, kPageHead);
    if (refresh) {
        httpd_resp_sendstr_chunk(req, "<meta http-equiv=\"refresh\" content=\"3;url=/status\">");
    }
    httpd_resp_sendstr_chunk(req, "</head><body>");
    httpd_resp_sendstr_chunk(req, body);
    httpd_resp_sendstr_chunk(req, "</body></html>");
    return httpd_resp_sendstr_chunk(req, nullptr);
}

bool read_body(httpd_req_t *req, char *body, size_t size)
{
    if (req->content_len >= size) {
        return false;
    }
    size_t got = 0;
    while (got < req->content_len) {
        const int n = httpd_req_recv(req, body + got, req->content_len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            return false;
        }
        got += n;
    }
    body[got] = '\0';
    return true;
}

// An optional field: one that's absent counts as empty. False only when it's
// there but too long (or holds a NUL), never quietly emptied.
bool optional_field(const char *body, const char *name, char *out, size_t size)
{
    if (form_value(body, name, out, size)) {
        return true;
    }
    const size_t length = std::strlen(name);
    for (const char *p = body; p != nullptr; p = std::strchr(p, '&') != nullptr ? std::strchr(p, '&') + 1 : nullptr) {
        if (std::strncmp(p, name, length) == 0 && p[length] == '=') {
            return false;
        }
    }
    return true;
}

// Called with the lock held.
bool pin_matches(const char *body)
{
    char pin[12];
    const bool ok = form_value(body, "pin", pin, sizeof(pin)) && std::strcmp(pin, s_pin) == 0;
    if (ok) {
        s_bad_pins = 0;
    } else if (++s_bad_pins >= kMaxBadPins) {
        s_bad_pins = 0;
        s_pin_reset = true;  // the service draws a new PIN
        ESP_LOGW(kTag, "setup: %d wrong PINs; a new PIN goes on the screen", kMaxBadPins);
    } else {
        ESP_LOGW(kTag, "setup: wrong PIN");
    }
    return ok;
}

esp_err_t handle_form(httpd_req_t *req)
{
    char status[260] = "";
    const char *key_hint = "";
    bool wifi_saved = false;
    {
        Lock lock;
        if (s_phase == SetupPhase::Connected) {
            std::snprintf(status, sizeof(status), "<p><b>%s</b> You can enter different details below.</p>",
                          s_detail);
        }
        key_hint = s_key_saved ? "Transcription is set. Leave these empty to keep it, or enter just a new token."
                               : "You can also add these later.";
        wifi_saved = s_wifi_saved;
    }
    // Before anything is saved on this unit, say that the save makes Pip's
    // permanent encryption key (the user's choice for release, 2026-12-15).
    const char *wifi_hint = wifi_saved ? "<p class=\"hint\">Leave both empty to keep the networks Pip knows.</p>"
                            : !store_is_open()
                                ? "<p class=\"hint\">This first save also makes the key that encrypts your "
                                  "details. It stays in Pip's chip for good; other firmware still installs "
                                  "afterwards.</p>"
                                : "";
    char page[sizeof(kForm) + sizeof(status) + 260];
    std::snprintf(page, sizeof(page), kForm, status, wifi_saved ? "" : " required", wifi_hint, key_hint);
    return send_page(req, page);
}

esp_err_t handle_save(httpd_req_t *req)
{
    char body[kMaxBody];
    if (!read_body(req, body, sizeof(body))) {
        wipe(body, sizeof(body));
        return send_page(req, "<p>That didn't arrive in one piece.</p><p><a href=\"/\">Back</a></p>");
    }
    Submission entered = {};
    const char *problem = nullptr;
    {
        Lock lock;
        if (!pin_matches(body)) {
            problem = "Wrong PIN. Check Pip's screen.";
        } else if (s_phase == SetupPhase::Connecting || s_submitted) {
            problem = "Pip is still trying the last details.";
        }
    }
    if (problem == nullptr) {
        char address[96] = "";
        const bool fits = optional_field(body, "ssid", entered.wifi.ssid, sizeof(entered.wifi.ssid)) &&
                          optional_field(body, "pass", entered.wifi.password, sizeof(entered.wifi.password)) &&
                          optional_field(body, "service", address, sizeof(address)) &&
                          optional_field(body, "key", entered.key, sizeof(entered.key));
        tidy_key(entered.key);
        bool wifi_saved = false;
        {
            Lock lock;
            wifi_saved = s_wifi_saved;
        }
        const bool keep_wifi = entered.wifi.ssid[0] == '\0' && entered.wifi.password[0] == '\0' && wifi_saved;
        if (!fits) {
            problem = "One of the fields is too long.";
        } else if (keep_wifi && address[0] == '\0' && entered.key[0] == '\0') {
            problem = "Enter a Wi-Fi network, or the transcription details.";
        } else if (!keep_wifi) {
            problem = check_wifi(entered.wifi.ssid, entered.wifi.password);
        }
        if (problem == nullptr) {
            problem = check_service(address, entered.service, sizeof(entered.service));
        }
        if (problem == nullptr) {
            const bool openai = entered.service[0] == '\0' && std::strncmp(entered.key, "sk-", 3) == 0;
            problem = check_key(entered.key, openai);
        }
        wipe(address, sizeof(address));
    }
    wipe(body, sizeof(body));
    if (problem != nullptr) {
        wipe(&entered, sizeof(entered));
        char page[200];
        std::snprintf(page, sizeof(page), "<p>%s</p><p><a href=\"/\">Back</a></p>", problem);
        return send_page(req, page);
    }
    {
        Lock lock;
        s_pending = entered;
        s_submitted = true;
        s_phase = SetupPhase::Connecting;
        std::snprintf(s_detail, sizeof(s_detail), "Trying your Wi-Fi...");
    }
    wipe(&entered, sizeof(entered));
    ESP_LOGI(kTag, "setup: details received");
    return send_page(req, "<p>Connecting to your Wi-Fi&hellip; This page updates by itself, and Pip's screen "
                          "shows the result too.</p>",
                     true);
}

esp_err_t handle_status(httpd_req_t *req)
{
    char page[400];
    bool refresh = false;
    {
        Lock lock;
        switch (s_phase) {
        case SetupPhase::Waiting:
            std::snprintf(page, sizeof(page), "<p>Nothing entered yet.</p><p><a href=\"/\">Enter the details</a></p>");
            break;
        case SetupPhase::Connecting:
            std::snprintf(page, sizeof(page), "<p>Connecting to your Wi-Fi&hellip;</p>");
            refresh = true;
            break;
        case SetupPhase::Connected:
            std::snprintf(page, sizeof(page),
                          "<p><b>%s</b></p>%s%s%s<p>Pip turns this network off in a minute. You can close this "
                          "page.</p>",
                          s_detail, s_hint[0] != '\0' ? "<p>Key set, ends in " : "", s_hint,
                          s_hint[0] != '\0' ? ".</p>" : "");
            break;
        case SetupPhase::Failed:
            std::snprintf(page, sizeof(page), "<p>%s</p><p><a href=\"/\">Try again</a></p>", s_detail);
            break;
        }
    }
    return send_page(req, page, refresh);
}

// Everything else, including phones' connectivity checks, goes to the page.
esp_err_t handle_missing(httpd_req_t *req, httpd_err_code_t error)
{
    if (std::strcmp(req->uri, "/favicon.ico") == 0) {
        return httpd_resp_send_err(req, error, nullptr);
    }
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", kPageUrl);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, nullptr, 0);
}

void dns_task(void *)
{
    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(53);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    if (sock < 0 || bind(sock, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
        ESP_LOGE(kTag, "setup: the DNS responder couldn't open port 53");
    } else {
        timeval timeout = {0, 200000};
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
        uint8_t query[512];
        uint8_t reply[512];
        while (!s_dns_stop) {
            sockaddr_in from = {};
            socklen_t from_length = sizeof(from);
            const int n = recvfrom(sock, query, sizeof(query), 0, reinterpret_cast<sockaddr *>(&from), &from_length);
            if (n <= 0) {
                continue;
            }
            // Only devices on the hotspot (192.168.4.0/24), never the home network.
            const uint32_t source = ntohl(from.sin_addr.s_addr);
            if ((source & 0xFFFFFF00u) != 0xC0A80400u) {
                continue;
            }
            const size_t length = dns_reply(query, static_cast<size_t>(n), kHotspotIp, reply, sizeof(reply));
            if (length > 0) {
                sendto(sock, reply, length, 0, reinterpret_cast<sockaddr *>(&from), from_length);
            }
        }
    }
    if (sock >= 0) {
        close(sock);
    }
    s_dns_task = nullptr;
    vTaskDelete(nullptr);
}

}  // namespace

void portal_open(const char *pin, bool key_saved, bool wifi_saved)
{
    if (s_lock == nullptr) {
        s_lock = xSemaphoreCreateMutex();
    }
    {
        Lock lock;
        std::snprintf(s_pin, sizeof(s_pin), "%s", pin);
        s_bad_pins = 0;
        s_pin_reset = false;
        s_key_saved = key_saved;
        s_wifi_saved = wifi_saved;
        s_phase = SetupPhase::Waiting;
        s_detail[0] = '\0';
        s_hint[0] = '\0';
        s_submitted = false;
    }
    // Phones probe for internet every few seconds; each probe is a "not found"
    // warning from the server before it reaches the redirect.
    esp_log_level_set("httpd_uri", ESP_LOG_ERROR);
    esp_log_level_set("httpd_txrx", ESP_LOG_ERROR);
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.lru_purge_enable = true;
    ESP_ERROR_CHECK(httpd_start(&s_server, &config));
    const struct {
        const char *uri;
        httpd_method_t method;
        esp_err_t (*handler)(httpd_req_t *);
    } routes[] = {
        {"/", HTTP_GET, handle_form},
        {"/save", HTTP_POST, handle_save},
        {"/status", HTTP_GET, handle_status},
    };
    for (const auto &route : routes) {
        httpd_uri_t uri = {};
        uri.uri = route.uri;
        uri.method = route.method;
        uri.handler = route.handler;
        ESP_ERROR_CHECK(httpd_register_uri_handler(s_server, &uri));
    }
    httpd_register_err_handler(s_server, HTTPD_404_NOT_FOUND, handle_missing);
    s_dns_stop = false;
    xTaskCreate(dns_task, "dns", 3072, nullptr, 4, &s_dns_task);
}

void portal_close()
{
    if (s_server != nullptr) {
        httpd_stop(s_server);
        s_server = nullptr;
    }
    s_dns_stop = true;
    for (int i = 0; i < 20 && s_dns_task != nullptr; ++i) {
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    Lock lock;
    wipe(&s_pending, sizeof(s_pending));
    s_submitted = false;
    s_pin[0] = '\0';
}

void portal_set_phase(SetupPhase phase, const char *detail, const char *key_hint)
{
    Lock lock;
    s_phase = phase;
    std::snprintf(s_detail, sizeof(s_detail), "%s", detail);
    std::snprintf(s_hint, sizeof(s_hint), "%s", key_hint != nullptr ? key_hint : "");
    if (key_hint != nullptr && key_hint[0] != '\0') {
        s_key_saved = true;
    }
}

bool portal_take(Submission &out)
{
    Lock lock;
    if (!s_submitted) {
        return false;
    }
    out = s_pending;
    wipe(&s_pending, sizeof(s_pending));
    s_submitted = false;
    return true;
}

bool portal_take_pin_reset()
{
    Lock lock;
    const bool reset = s_pin_reset;
    s_pin_reset = false;
    return reset;
}

void portal_set_pin(const char *pin)
{
    Lock lock;
    std::snprintf(s_pin, sizeof(s_pin), "%s", pin);
}

}  // namespace pip::net
