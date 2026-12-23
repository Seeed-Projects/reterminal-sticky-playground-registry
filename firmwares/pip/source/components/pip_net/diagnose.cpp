// The Wi-Fi tool's connection check (plan §4.3): join a saved network, then
// test the address, names, the router, the internet and whether a sign-in
// page is in the way, then watch the signal for a minute. Each step's result
// is a sentence for Pip's screen, which may name the network and addresses;
// the log gets numbers only.
//
// It reaches three outside hosts: the DNS server for one name lookup, 1.1.1.1
// (Cloudflare) for pings, and detectportal.firefox.com (Mozilla's captive
// portal check) over plain HTTP.
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "internal.h"
#include "lwip/inet.h"
#include "lwip/ip_addr.h"
#include "lwip/netdb.h"
#include "ping/ping_sock.h"

namespace pip::net {
namespace {

constexpr char kTag[] = "net";
constexpr char kLookupHost[] = "detectportal.firefox.com";
constexpr char kPortalCheckUrl[] = "http://detectportal.firefox.com/success.txt";
constexpr char kInternetHost[] = "1.1.1.1";
constexpr int kPings = 5;
constexpr uint32_t kSignalEveryMs = 2000;

SemaphoreHandle_t s_lock = nullptr;
Diagnosis s_diagnosis;

struct Lock {
    Lock() { xSemaphoreTake(s_lock, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(s_lock); }
};

void report(Step step, Outcome outcome, const char *format, ...) __attribute__((format(printf, 3, 4)));

void report(Step step, Outcome outcome, const char *format, ...)
{
    Lock lock;
    const int i = static_cast<int>(step);
    s_diagnosis.outcomes[i] = outcome;
    va_list args;
    va_start(args, format);
    std::vsnprintf(s_diagnosis.details[i], sizeof(s_diagnosis.details[i]), format, args);
    va_end(args);
    ++s_diagnosis.revision;
}

void skip_from(Step first)
{
    for (int i = static_cast<int>(first); i < Diagnosis::kSteps; ++i) {
        report(static_cast<Step>(i), Outcome::Skipped, "Skipped.");
    }
}

struct PingResult {
    SemaphoreHandle_t done = nullptr;
    int answered = 0;
    uint32_t total_ms = 0;
};

void on_ping_success(esp_ping_handle_t ping, void *arg)
{
    auto *result = static_cast<PingResult *>(arg);
    uint32_t elapsed = 0;
    esp_ping_get_profile(ping, ESP_PING_PROF_TIMEGAP, &elapsed, sizeof(elapsed));
    ++result->answered;
    result->total_ms += elapsed;
}

void on_ping_end(esp_ping_handle_t, void *arg)
{
    xSemaphoreGive(static_cast<PingResult *>(arg)->done);
}

// kPings pings to an IPv4 address; how many answered and the average time.
bool ping(const char *address, int &answered, uint32_t &average_ms)
{
    answered = 0;
    average_ms = 0;
    ip_addr_t target = {};
    if (address[0] == '\0' || !ipaddr_aton(address, &target)) {
        return false;
    }
    PingResult result;
    result.done = xSemaphoreCreateBinary();
    esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
    config.target_addr = target;
    config.count = kPings;
    config.interval_ms = 300;
    config.timeout_ms = 1000;
    esp_ping_callbacks_t callbacks = {};
    callbacks.cb_args = &result;
    callbacks.on_ping_success = on_ping_success;
    callbacks.on_ping_end = on_ping_end;
    esp_ping_handle_t session = nullptr;
    bool ran = esp_ping_new_session(&config, &callbacks, &session) == ESP_OK && esp_ping_start(session) == ESP_OK;
    if (ran) {
        ran = xSemaphoreTake(result.done, pdMS_TO_TICKS(kPings * 1500 + 2000)) == pdTRUE;
        esp_ping_stop(session);
    }
    if (session != nullptr) {
        esp_ping_delete_session(session);
    }
    vSemaphoreDelete(result.done);
    answered = result.answered;
    average_ms = result.answered > 0 ? result.total_ms / result.answered : 0;
    return ran;
}

}  // namespace

void diagnose_init()
{
    if (s_lock == nullptr) {
        s_lock = xSemaphoreCreateMutex();
    }
}

Diagnosis diagnosis()
{
    Lock lock;
    return s_diagnosis;
}

void diagnose(const volatile bool *abort)
{
    {
        Lock lock;
        const uint32_t revision = s_diagnosis.revision;
        s_diagnosis = Diagnosis();
        s_diagnosis.revision = revision + 1;
        s_diagnosis.running = true;
    }
    const auto finish = [] {
        Lock lock;
        s_diagnosis.running = false;
        ++s_diagnosis.revision;
    };

    // Join.
    report(Step::Join, Outcome::Running, "Joining a saved network...");
    uint32_t took = 0;
    int reason = 0;
    int slot = -1;
    char name[33] = "";
    if (!join_saved(took, reason, slot, name, sizeof(name))) {
        report(Step::Join, Outcome::Failed, "Couldn't join a saved network: %s.", link_reason_text(reason));
        skip_from(Step::Address);
        ESP_LOGW(kTag, "check: couldn't join (reason %d)", reason);
        finish();
        return;
    }
    int8_t rssi = 0;
    uint8_t channel = 0;
    link_signal(rssi, channel);
    report(Step::Join, rssi < -80 ? Outcome::Warning : Outcome::Passed,
           "%s in %.1f s, channel %u, %d dBm (%s).", name, took / 1000.0, static_cast<unsigned>(channel), rssi,
           signal_word(rssi));

    // Address (DHCP).
    char address[24];
    char gateway[24];
    char dns[24];
    link_address(address, sizeof(address));
    link_details(gateway, dns, sizeof(gateway));
    if (address[0] == '\0') {
        report(Step::Address, Outcome::Failed, "The router gave Pip no address (DHCP).");
        skip_from(Step::Names);
        finish();
        return;
    }
    report(Step::Address, Outcome::Passed, "%s, router %s, DNS %s.", address, gateway[0] != '\0' ? gateway : "unknown",
           dns[0] != '\0' ? dns : "unknown");

    // Names.
    report(Step::Names, Outcome::Running, "Looking up a name...");
    const int64_t lookup_start = esp_timer_get_time();
    addrinfo hints = {};
    hints.ai_family = AF_INET;
    addrinfo *found = nullptr;
    const bool resolved = getaddrinfo(kLookupHost, nullptr, &hints, &found) == 0 && found != nullptr;
    if (found != nullptr) {
        freeaddrinfo(found);
    }
    const int lookup_ms = static_cast<int>((esp_timer_get_time() - lookup_start) / 1000);
    if (resolved) {
        report(Step::Names, lookup_ms > 1000 ? Outcome::Warning : Outcome::Passed, "Names resolve, in %d ms.",
               lookup_ms);
    } else {
        report(Step::Names, Outcome::Failed, "Names don't resolve: the DNS server didn't answer.");
    }

    // The router.
    report(Step::Router, Outcome::Running, "Pinging the router...");
    int answered = 0;
    uint32_t average = 0;
    ping(gateway, answered, average);
    if (answered == kPings) {
        report(Step::Router, Outcome::Passed, "The router answers in %u ms.", static_cast<unsigned>(average));
    } else if (answered > 0) {
        report(Step::Router, Outcome::Warning, "The router answered %d of %d pings, in %u ms.", answered, kPings,
               static_cast<unsigned>(average));
    } else {
        report(Step::Router, Outcome::Warning, "The router doesn't answer pings. Some never do.");
    }
    const int router_answered = answered;

    // The internet.
    report(Step::Internet, Outcome::Running, "Pinging the internet...");
    ping(kInternetHost, answered, average);
    if (answered == kPings) {
        report(Step::Internet, average > 200 ? Outcome::Warning : Outcome::Passed,
               "The internet (%s) answers in %u ms.", kInternetHost, static_cast<unsigned>(average));
    } else if (answered > 0) {
        report(Step::Internet, Outcome::Warning, "The internet answered %d of %d pings, in %u ms.", answered, kPings,
               static_cast<unsigned>(average));
    } else {
        report(Step::Internet, Outcome::Failed, "No answer from the internet (%s).", kInternetHost);
    }
    ESP_LOGI(kTag, "check: joined in %u ms, rssi %d; names %s in %d ms; router %d/%d; internet %d/%d in %u ms",
             static_cast<unsigned>(took), rssi, resolved ? "ok" : "failed", lookup_ms, router_answered, kPings,
             answered, kPings, static_cast<unsigned>(average));

    // A sign-in page (captive portal) in the way.
    report(Step::SignIn, Outcome::Running, "Checking for a sign-in page...");
    std::string body;
    int status = 0;
    const bool fetched = https_get(kPortalCheckUrl, 1024, body, status);
    if (fetched && body.rfind("success", 0) == 0) {
        report(Step::SignIn, Outcome::Passed, "No sign-in page in the way.");
    } else if (status != 0) {
        report(Step::SignIn, Outcome::Warning, "This network shows a sign-in page first (HTTP %d).", status);
    } else {
        report(Step::SignIn, Outcome::Failed, "Couldn't reach the web.");
    }
    ESP_LOGI(kTag, "check: sign-in check HTTP %d, %s", status, fetched ? "answered" : "no answer");

    // The signal over a minute.
    for (int i = 0; i < Diagnosis::kSignalSamples && !(abort != nullptr && *abort) && link_connected(); ++i) {
        if (link_signal(rssi, channel)) {
            Lock lock;
            s_diagnosis.signal[s_diagnosis.signal_count++] = rssi;
            ++s_diagnosis.revision;
        }
        vTaskDelay(pdMS_TO_TICKS(kSignalEveryMs));
    }
    finish();
}

}  // namespace pip::net
