// Pip's network service: one task owns Wi-Fi and runs one job at a time, then
// switches the radio off. The UI talks to it through requests and status
// snapshots (pip/net/net.h).
#include "pip/net/net.h"

#include <sys/time.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "internal.h"
#include "pip/env/weather.h"
#include "pip/net/wire.h"
#include "pip/notes/notes.h"

namespace pip::net {
namespace {

constexpr char kTag[] = "net";
// Free for public use, with no vendor-zone requirement (unlike pool.ntp.org).
constexpr char kTimeServer[] = "time.cloudflare.com";
constexpr char kAlphabet[] = "abcdefghjkmnpqrstuvwxyz23456789";  // no i, l, o, 0 or 1
constexpr uint32_t kJoinTimeoutMs = 20000;
constexpr uint32_t kRejoinPauseMs = 3000;  // radio off before the one retry
constexpr uint32_t kSntpTimeoutMs = 10000;
constexpr int64_t kSetupWindowUs = 10 * 60 * 1000000LL;
constexpr int64_t kLingerUs = 60 * 1000000LL;  // keeps the result page reachable after a success
constexpr int64_t kPortalIdleUs = 10 * 60 * 1000000LL;  // the phone page closes after this long unused
constexpr size_t kWeatherMaxBytes = 16 * 1024;
constexpr size_t kPlaceMaxBytes = 8 * 1024;

enum class Command : uint8_t {
    Sync, Setup, SetupStop, Forget, ForgetNetwork, Portal, PortalStop, Survey, Check, Transcribe, Listen, ListenStop,
    CaptureStart, CaptureStop, Shutdown
};
constexpr uint32_t kHopDwellMs = 250;     // 2.75 s for channels 1 to 11 (PHASE2_LOG.md, F2 and F3)
constexpr uint32_t kPinnedDwellMs = 1000;  // one channel: its rate once a second
constexpr int64_t kListenPublishUs = 1000000;

QueueHandle_t s_commands = nullptr;
SemaphoreHandle_t s_lock = nullptr;  // guards s_status and the clock hand-over
SemaphoreHandle_t s_shutdown_done = nullptr;
Status s_status;
volatile bool s_abort = false;
bool s_clock_ready = false;
int64_t s_clock_epoch = 0;
uint32_t s_clock_at_ms = 0;
bool s_weather_ready = false;
bool s_weather_fahrenheit = false;
std::string s_weather_json;

// A place search asked for by the phone page, answered by the service task.
SemaphoreHandle_t s_place_done = nullptr;
bool s_place_pending = false;
char s_place_query[64] = "";
bool s_place_fahrenheit = false;
bool s_place_ok = false;
char s_place_result[80] = "";

std::atomic<bool> s_restart{false};  // a firmware upload finished
std::atomic<int> s_forget_slot{-1};    // the network ForgetNetwork erases
Survey s_survey;                       // the last scan, under s_lock
Listening s_listening;                 // the last or current listening session, under s_lock
std::atomic<int> s_listen_pin{0};      // the channel to stay on; 0 to hop
// A capture the UI asked to start while listening: the filter, and the notable
// row for a one-network capture (-1: not one-network). Read by run_listen.
std::atomic<int> s_capture_filter{-1};  // -1: no start pending; else a CaptureFilter
std::atomic<int> s_capture_index{-1};   // the notable row for OneNetwork
constexpr char kCaptureDir[] = "/sdcard/pip/capture";
VoiceHooks s_voice;                    // set once at start-up

struct Lock {
    Lock() { xSemaphoreTake(s_lock, portMAX_DELAY); }
    ~Lock() { xSemaphoreGive(s_lock); }
};

template <typename Change>
void update(Change change)
{
    Lock lock;
    change(s_status);
    ++s_status.revision;
}

void set_text(char *out, size_t size, const char *text)
{
    std::snprintf(out, size, "%s", text);
}

// Puts the saved networks' names into the status.
void show_networks(Status &s)
{
    char names[kMaxNetworks][33];
    s.wifi_saved = store_network_names(names) > 0;
    for (int slot = 0; slot < kMaxNetworks; ++slot) {
        set_text(s.networks[slot], sizeof(s.networks[slot]), names[slot]);
    }
}

char random_char()
{
    return kAlphabet[esp_random() % (sizeof(kAlphabet) - 1)];
}

void new_pin(char *out, size_t size)
{
    std::snprintf(out, size, "%06u", static_cast<unsigned>(esp_random() % 1000000));
}

void send(Command command)
{
    if (s_commands != nullptr) {
        xQueueSend(s_commands, &command, 0);
    }
}

// Sets the clock over SNTP on the joined network. True when the server answered.
bool sync_clock()
{
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(kTimeServer);
    if (esp_netif_sntp_init(&config) != ESP_OK) {
        ESP_LOGW(kTag, "SNTP didn't start");
        return false;
    }
    bool synced = false;
    for (uint32_t waited = 0; !synced && waited < kSntpTimeoutMs && !s_abort; waited += 250) {
        synced = esp_netif_sntp_sync_wait(pdMS_TO_TICKS(250)) == ESP_OK;
    }
    if (synced) {
        timeval now = {};
        gettimeofday(&now, nullptr);
        // The monotonic millisecond at which this UTC second began.
        const auto at_ms = static_cast<uint32_t>(esp_timer_get_time() / 1000 - now.tv_usec / 1000);
        store_set_synced_at(now.tv_sec);
        Lock lock;
        s_clock_epoch = now.tv_sec;
        s_clock_at_ms = at_ms;
        s_clock_ready = true;
        s_status.synced_at = now.tv_sec;
        ++s_status.revision;
        ESP_LOGI(kTag, "clock synced over SNTP");
    } else {
        ESP_LOGW(kTag, "the time server didn't answer");
    }
    esp_netif_sntp_deinit();
    return synced;
}

// Fetches the weather for the saved place while online. Returns false when
// there's no place or the fetch failed (the status says which).
bool fetch_weather()
{
    char label[64];
    double latitude = 0;
    double longitude = 0;
    if (!store_load_place(label, sizeof(label), latitude, longitude)) {
        return false;
    }
    const bool fahrenheit = store_fahrenheit();
    std::string body;
    int status = 0;
    const std::string url =
        env::forecast_url(latitude, longitude, fahrenheit ? env::Units::Fahrenheit : env::Units::Celsius);
    if (!https_get(url, kWeatherMaxBytes, body, status)) {
        ESP_LOGW(kTag, "weather: fetch failed (HTTP %d)", status);
        update([&](Status &s) {
            if (status != 0) {
                std::snprintf(s.weather_line, sizeof(s.weather_line), "The weather service said no (HTTP %d).",
                              status);
            } else {
                set_text(s.weather_line, sizeof(s.weather_line), "Couldn't reach the weather service.");
            }
        });
        return false;
    }
    ESP_LOGI(kTag, "weather: fetched (%u bytes); internal RAM free %u, lowest so far %u",
             static_cast<unsigned>(body.size()), static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
             static_cast<unsigned>(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)));
    Lock lock;
    s_weather_json = std::move(body);
    s_weather_fahrenheit = fahrenheit;
    s_weather_ready = true;
    s_status.weather_line[0] = '\0';
    ++s_status.revision;
    return true;
}

// Looks a place up by name and saves it with the units (an empty query keeps
// the saved place and changes the units only), then fetches its weather.
bool set_place(const char *query, bool fahrenheit, char *result, size_t size)
{
    if (query[0] != '\0') {
        std::string body;
        int status = 0;
        env::Place place;
        if (!https_get(env::place_search_url(query), kPlaceMaxBytes, body, status)) {
            std::snprintf(result, size, "Couldn't reach the place search (HTTP %d).", status);
            return false;
        }
        if (!env::parse_place(body, place)) {
            std::snprintf(result, size, "No place found by that name.");
            return false;
        }
        const std::string label = notes::clean(place.label, 63, false);
        if (store_save_place(label.c_str(), place.latitude, place.longitude) != ESP_OK) {
            std::snprintf(result, size, "Pip couldn't save the place.");
            return false;
        }
        update([&](Status &s) { set_text(s.place, sizeof(s.place), label.c_str()); });
        ESP_LOGI(kTag, "weather: place set");
    }
    store_set_fahrenheit(fahrenheit);
    update([&](Status &s) { s.fahrenheit = fahrenheit; });
    char label[64];
    double latitude = 0;
    double longitude = 0;
    if (!store_load_place(label, sizeof(label), latitude, longitude)) {
        std::snprintf(result, size, "Enter a town or postal code first.");
        return false;
    }
    std::snprintf(result, size, "%s", label);
    fetch_weather();
    return true;
}

const char *sent_sentence(Sent sent)
{
    switch (sent) {
    case Sent::Refused:
        return "The transcription service turned down Pip's key.";
    case Sent::Unreachable:
        return "Pip couldn't reach the transcription service.";
    default:
        return "The transcription service couldn't take a note.";
    }
}

// While joined: sends the waiting voice notes, oldest first, and hands each
// text back. Stops when the service turns Pip away or can't be reached; a
// note it can't take is skipped this time. Returns how many got their text.
int transcribe_waiting()
{
    if (s_voice.waiting == nullptr) {
        return 0;
    }
    char base[96];
    char key[200];
    if (!store_load_service(base, sizeof(base)) || !store_load_key(key, sizeof(key))) {
        wipe(key, sizeof(key));
        return 0;
    }
    const std::vector<std::string> names = s_voice.waiting();
    int done = 0;
    int failed = 0;
    Sent stopped = Sent::Done;
    for (const std::string &name : names) {
        if (s_abort) {
            break;
        }
        const std::string path = s_voice.claim(name);
        if (path.empty()) {
            continue;
        }
        update([&](Status &s) {
            std::snprintf(s.voice_line, sizeof(s.voice_line), "Sending voice note %d of %d...", done + failed + 1,
                          static_cast<int>(names.size()));
        });
        std::string text;
        int status = 0;
        const Sent sent = upload_note(base, key, path.c_str(), &s_abort, text, status);
        s_voice.done(name, sent == Sent::Done, text);
        if (sent == Sent::Done) {
            ++done;
        } else if (sent == Sent::Failed) {
            ++failed;
        } else {
            stopped = sent;
            break;
        }
    }
    wipe(key, sizeof(key));
    if (names.empty() || stopped == Sent::Stopped) {
        return done;
    }
    ESP_LOGI(kTag, "voice: %d note%s transcribed, %d failed%s", done, done == 1 ? "" : "s", failed,
             stopped == Sent::Done ? "" : "; stopped");
    update([&](Status &s) {
        if (stopped != Sent::Done) {
            set_text(s.voice_line, sizeof(s.voice_line), sent_sentence(stopped));
        } else if (failed > 0) {
            std::snprintf(s.voice_line, sizeof(s.voice_line), "Transcribed %d; the service couldn't take %d.", done,
                          failed);
        } else {
            std::snprintf(s.voice_line, sizeof(s.voice_line), "Transcribed %d voice note%s.", done,
                          done == 1 ? "" : "s");
        }
    });
    return done;
}

// For the jobs that run by themselves (a sync, sending voice notes) and the
// phone page: one more try after a failed join, with the radio off for a
// moment in between. On 2026-11-06 a join half a minute after the last one
// was turned away for its whole 20 s (reason 205), and the next job, after
// the radio had been off, joined at once; on 2026-11-12 opening the phone
// page failed once (reason 201) and worked when tried again by hand. Setup
// and the connection check report the first failure.
bool join_saved_retrying(uint32_t &took_ms, int &reason, int &slot)
{
    if (join_saved(took_ms, reason, slot)) {
        return true;
    }
    if (s_abort) {
        return false;
    }
    ESP_LOGW(kTag, "join failed after %u ms (reason %d); radio off for %u s, then once more",
             static_cast<unsigned>(took_ms), reason, static_cast<unsigned>(kRejoinPauseMs / 1000));
    link_stop();
    for (uint32_t waited = 0; waited < kRejoinPauseMs && !s_abort; waited += 100) {
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    if (s_abort) {
        return false;
    }
    link_start();
    uint32_t again = 0;
    const bool joined = join_saved(again, reason, slot);
    ESP_LOGI(kTag, "the second join %s after %u ms", joined ? "worked" : "failed too", static_cast<unsigned>(again));
    took_ms += kRejoinPauseMs + again;
    return joined;
}

// Joins Wi-Fi only when there's something to send and somewhere to send it.
void run_transcribe()
{
    char base[96];
    if (!store_has_wifi() || s_voice.waiting == nullptr || !store_load_service(base, sizeof(base)) ||
        s_voice.waiting().empty()) {
        return;
    }
    update([](Status &s) { s.activity = Activity::Transcribing; });
    link_start();
    uint32_t took = 0;
    int reason = 0;
    int slot = -1;
    if (join_saved_retrying(took, reason, slot)) {
        ESP_LOGI(kTag, "voice: Wi-Fi connected in %u ms", static_cast<unsigned>(took));
        transcribe_waiting();
        link_disconnect();
    } else {
        ESP_LOGW(kTag, "voice: couldn't join a saved network (reason %d)", reason);
        update([&](Status &s) {
            std::snprintf(s.voice_line, sizeof(s.voice_line), "Couldn't join Wi-Fi to send voice notes: %s.",
                          link_reason_text(reason));
        });
    }
    link_stop();
    update([](Status &s) { s.activity = Activity::Off; });
}

void run_sync()
{
    if (!store_has_wifi()) {
        update([](Status &s) { set_text(s.result, sizeof(s.result), "No Wi-Fi saved yet."); });
        return;
    }
    update([](Status &s) {
        s.activity = Activity::Syncing;
        s.result[0] = '\0';
    });
    link_start();
    uint32_t took = 0;
    int reason = 0;
    int slot = -1;
    const bool joined = join_saved_retrying(took, reason, slot);
    char result[80];
    if (!joined) {
        std::snprintf(result, sizeof(result), "Couldn't join a saved network: %s.", link_reason_text(reason));
        ESP_LOGW(kTag, "sync: couldn't join a saved network after %u ms (reason %d)", static_cast<unsigned>(took),
                 reason);
    } else {
        ESP_LOGI(kTag, "sync: Wi-Fi connected in %u ms", static_cast<unsigned>(took));
        const bool synced = !s_abort && sync_clock();
        const bool weather = !s_abort && fetch_weather();
        set_text(result, sizeof(result),
                 synced ? (weather ? "Clock synced; weather updated." : "Clock synced.")
                        : "Joined Wi-Fi, but the time server didn't answer.");
        if (!s_abort) {
            transcribe_waiting();
        }
        link_disconnect();
    }
    link_stop();
    update([&](Status &s) {
        s.activity = Activity::Off;
        set_text(s.result, sizeof(s.result), result);
    });
}

void run_forget()
{
    const esp_err_t result = store_forget();
    ESP_LOGI(kTag, "forget every saved network, the key and the transcription service: %s", esp_err_to_name(result));
    update([&](Status &s) {
        if (result == ESP_OK) {
            s.key_set = false;
            s.key_hint[0] = '\0';
            s.voice_service[0] = '\0';
            s.voice_line[0] = '\0';
        }
        show_networks(s);
        set_text(s.result, sizeof(s.result),
                 result == ESP_OK ? "Forgot every network and the key." : "Couldn't erase the saved details.");
    });
}

void run_forget_network()
{
    const int slot = s_forget_slot.exchange(-1);
    const esp_err_t result = store_forget_network(slot);
    ESP_LOGI(kTag, "forget saved network %d: %s", slot, esp_err_to_name(result));
    update([&](Status &s) {
        show_networks(s);
        set_text(s.result, sizeof(s.result), result == ESP_OK ? "Forgot that network." : "Couldn't forget it.");
    });
}

// Scans every channel once and keeps the result for the Wi-Fi tool.
void run_survey()
{
    update([](Status &s) { s.activity = Activity::Surveying; });
    link_start();
    Survey survey;
    const int found = link_scan(survey.networks, kSurveyMax);
    link_stop();
    survey.ok = found >= 0;
    survey.found = found > 0 ? found : 0;
    survey.count = std::min(survey.found, kSurveyMax);
    {
        Lock lock;
        survey.revision = s_survey.revision + 1;
        s_survey = survey;
    }
    update([](Status &s) { s.activity = Activity::Off; });
    ESP_LOGI(kTag, "survey: %d networks heard", survey.found);
}

void run_check()
{
    update([](Status &s) { s.activity = Activity::Checking; });
    link_start();
    diagnose(&s_abort);
    link_disconnect();
    link_stop();
    update([](Status &s) { s.activity = Activity::Off; });
}

// Listens until stopped, shut down or kListenMaxS, hopping channels 1 to 11
// or staying on s_listen_pin. A sync or voice notes asked for meanwhile run
// afterwards; setup, the phone page, the survey and the check are dropped
// (the UI doesn't offer them while Pip listens). True when it ended in a shutdown.
bool run_listen()
{
    update([](Status &s) { s.activity = Activity::Listening; });
    int pin = s_listen_pin.load();
    int channel = pin != 0 ? pin : kHopFirst;
    listen_start(channel);
    const int64_t start = esp_timer_get_time();
    int64_t published_at = 0;
    bool shutdown = false;
    bool stopped = false;
    bool capped = false;
    bool sync_waiting = false;
    bool transcribe_waiting = false;
    uint32_t events = 0;
    uint32_t overflow = 0;
    const auto publish = [&](bool running) {
        static Listening snapshot;  // only this task publishes: not on its stack
        listen_snapshot(snapshot, events, overflow);
        snapshot.running = running;
        snapshot.capped = capped;
        snapshot.pinned = static_cast<uint8_t>(pin);
        snapshot.seconds = static_cast<uint32_t>((esp_timer_get_time() - start) / 1000000);
        CaptureStatus capture;
        capture_status(capture);
        snapshot.capturing = capture.active;
        snapshot.capture_filter = capture.filter;
        snapshot.capture_channel = capture.channel;
        snapshot.capture_records = capture.records;
        snapshot.capture_dropped = capture.dropped;
        snapshot.capture_bytes = capture.bytes;
        snapshot.capture_files = capture.files;
        snapshot.capture_error = capture.error;
        snapshot.pwn_seen = pwn_seen();
        Lock lock;
        snapshot.revision = s_listening.revision + 1;
        s_listening = snapshot;
    };
    // Starts the capture the UI asked for (filter in s_capture_filter), if any.
    const auto begin_capture = [&]() {
        const int raw = s_capture_filter.exchange(-1);
        if (raw < 0 || capturing()) {
            return;
        }
        const auto filter = static_cast<CaptureFilter>(raw);
        uint8_t target[6] = {};
        if (filter == CaptureFilter::OneNetwork && !listen_capture_target(s_capture_index.load(), target)) {
            ESP_LOGW(kTag, "capture: that network is no longer in view");
            return;
        }
        capture_start(kCaptureDir, filter, filter == CaptureFilter::OneNetwork ? target : nullptr, pin);
    };
    publish(true);
    while (!stopped) {
        const int64_t arrived = esp_timer_get_time();
        Command command;
        if (xQueueReceive(s_commands, &command, pdMS_TO_TICKS(pin != 0 ? kPinnedDwellMs : kHopDwellMs)) == pdTRUE) {
            switch (command) {
            case Command::Shutdown:
                shutdown = true;
                stopped = true;
                break;
            case Command::ListenStop:
                stopped = true;
                break;
            case Command::Forget:
                run_forget();
                break;
            case Command::ForgetNetwork:
                run_forget_network();
                break;
            case Command::Sync:
                sync_waiting = true;
                break;
            case Command::Transcribe:
                transcribe_waiting = true;
                break;
            case Command::CaptureStart:
                begin_capture();
                break;
            case Command::CaptureStop:
                capture_stop();
                break;
            default:
                break;  // Listen: a channel to stay on, or all of them again (read below)
            }
        }
        const int64_t now = esp_timer_get_time();
        listen_dwell_done(channel, static_cast<uint32_t>((now - arrived) / 1000));
        pwn_drain();  // decode any Pwnagotchi candidates heard this dwell (plan §4.2, Stage 2)
        if (now - start >= static_cast<int64_t>(kListenMaxS) * 1000000) {
            capped = true;
            stopped = true;
        }
        if (stopped) {
            break;
        }
        const int asked = s_listen_pin.load();
        const int next = asked != 0 ? asked : (pin != 0 ? kHopFirst : next_hop_channel(channel));
        pin = asked;
        if (next != channel && listen_tune(next)) {
            channel = next;
            capture_tune(pin);  // the status channel; a hopping capture shows 0
        }
        if (now - published_at >= kListenPublishUs) {
            publish(true);
            published_at = now;
        }
    }
    if (capturing()) {
        capture_stop();  // flush and close the file while the card is still mounted
    }
    listen_stop();
    publish(false);
    {
        Lock lock;
        ESP_LOGI(kTag,
                 "listen: %u s, %u frames, %u networks, deauth %u, disassoc %u, EAPOL %u, handshakes %u, bursts %u, "
                 "no room for %u%s",
                 static_cast<unsigned>(s_listening.seconds), static_cast<unsigned>(s_listening.frames),
                 static_cast<unsigned>(s_listening.networks), static_cast<unsigned>(s_listening.deauth),
                 static_cast<unsigned>(s_listening.disassoc), static_cast<unsigned>(s_listening.eapol),
                 static_cast<unsigned>(s_listening.handshakes), static_cast<unsigned>(s_listening.bursts),
                 static_cast<unsigned>(overflow), capped ? " (stopped at the limit)" : "");
    }
    update([](Status &s) { s.activity = Activity::Off; });
    if (!shutdown) {
        if (sync_waiting) {
            send(Command::Sync);
        }
        if (transcribe_waiting) {
            send(Command::Transcribe);
        }
    }
    return shutdown;
}

// One try with details from the page. True once they're joined and saved.
// Checks the transcription details from the setup page with the service and
// saves them. nullptr on success or when none were entered, otherwise a
// sentence for the page. `saved` and `hint` (the key's last four characters)
// tell what was kept.
const char *try_transcription(const Submission &entered, bool &saved, char *hint, size_t hint_size)
{
    saved = false;
    hint[0] = '\0';
    if (entered.service[0] == '\0' && entered.key[0] == '\0') {
        return nullptr;
    }
    char base[96];
    char key[200];
    if (entered.service[0] != '\0') {
        set_text(base, sizeof(base), entered.service);
    } else if (std::strncmp(entered.key, "sk-", 3) == 0) {
        set_text(base, sizeof(base), kOpenAiBase);
    } else if (!store_load_service(base, sizeof(base))) {
        return "Enter the bridge's address with its token.";
    }
    if (entered.key[0] != '\0') {
        set_text(key, sizeof(key), entered.key);
    } else if (!store_load_key(key, sizeof(key))) {
        return "Enter the bridge's token with its address.";
    }
    update([](Status &s) { set_text(s.setup_line, sizeof(s.setup_line), "Checking the transcription details..."); });
    int status = 0;
    const Sent checked = check_service_key(base, key, status);
    ESP_LOGI(kTag, "setup: the transcription service %s (HTTP %d)",
             checked == Sent::Done ? "accepted the key" : "didn't accept the key", status);
    const char *problem = nullptr;
    if (checked == Sent::Done) {
        if (store_save_service(base) != ESP_OK || store_save_key(key) != ESP_OK) {
            problem = "Pip couldn't save the transcription details. Try again.";
        } else {
            saved = true;
            key_hint(key, hint, hint_size);
        }
    } else if (checked == Sent::Refused) {
        problem = is_openai(base) ? "OpenAI didn't accept that key." : "The bridge didn't accept that token.";
    } else if (checked == Sent::Unreachable) {
        problem = "Pip couldn't reach the bridge at that address. Is it running, and on this network?";
    } else {
        problem = "Something answered at that address, but not like a transcription service.";
    }
    wipe(key, sizeof(key));
    return problem;
}

// Tries what the setup page sent: joins the new network (or, with no name
// entered, a saved one), saves it, sets the clock, then checks and saves the
// transcription details. True when everything entered worked.
bool try_submission(Submission &entered)
{
    const bool new_wifi = entered.wifi.ssid[0] != '\0';
    update([&](Status &s) {
        set_text(s.setup_line, sizeof(s.setup_line), new_wifi ? "Trying your Wi-Fi..." : "Joining your Wi-Fi...");
    });
    uint32_t took = 0;
    int reason = 0;
    int slot = -1;
    const bool joined = new_wifi ? link_connect(entered.wifi, kJoinTimeoutMs, &s_abort, took, reason)
                                 : join_saved(took, reason, slot);
    if (!joined) {
        char detail[120];
        std::snprintf(detail, sizeof(detail),
                      new_wifi ? "Pip couldn't join that network: %s. Check the name and the password."
                               : "Pip couldn't join a saved network: %s.",
                      link_reason_text(reason));
        portal_set_phase(SetupPhase::Failed, detail, nullptr);
        update([&](Status &s) {
            std::snprintf(s.setup_line, sizeof(s.setup_line), "Couldn't join: %s. Check the details on the page.",
                          link_reason_text(reason));
        });
        ESP_LOGW(kTag, "setup: couldn't join after %u ms (reason %d)", static_cast<unsigned>(took), reason);
        return false;
    }
    const esp_err_t saved = new_wifi ? store_add_wifi(entered.wifi, slot) : ESP_OK;
    if (saved != ESP_OK) {
        portal_set_phase(SetupPhase::Failed, "Pip joined your Wi-Fi but couldn't save the details. Try again.",
                         nullptr);
        update([](Status &s) {
            set_text(s.setup_line, sizeof(s.setup_line), "Joined, but saving failed. Try again on the page.");
        });
        ESP_LOGE(kTag, "setup: saving the details failed: %s", esp_err_to_name(saved));
        link_disconnect();
        return false;
    }
    ESP_LOGI(kTag, "setup: Wi-Fi connected in %u ms%s", static_cast<unsigned>(took),
             new_wifi ? "; details saved to encrypted nvs" : " (a saved network)");
    const bool synced = sync_clock();
    bool voice_saved = false;
    char hint[12] = "";
    const char *voice_problem = try_transcription(entered, voice_saved, hint, sizeof(hint));
    char label[48] = "";
    if (voice_saved) {
        char base[96];
        store_load_service(base, sizeof(base));
        service_label(base, label, sizeof(label));
    }
    char detail[200];
    if (voice_problem != nullptr) {
        std::snprintf(detail, sizeof(detail), "%s %s",
                      new_wifi ? "Wi-Fi connected and saved, but:" : "Wi-Fi is fine, but:", voice_problem);
        portal_set_phase(SetupPhase::Failed, detail, nullptr);
    } else {
        std::snprintf(detail, sizeof(detail), "%s%s",
                      !new_wifi ? "Pip joined your Wi-Fi."
                      : synced  ? "Wi-Fi connected and saved, and Pip set its clock."
                                : "Wi-Fi connected and saved. (Pip couldn't set its clock yet.)",
                      voice_saved ? " Voice notes go to your transcription service now." : "");
        portal_set_phase(SetupPhase::Connected, detail, hint);
    }
    update([&](Status &s) {
        show_networks(s);
        if (voice_saved) {
            s.key_set = true;
            set_text(s.key_hint, sizeof(s.key_hint), hint);
            set_text(s.voice_service, sizeof(s.voice_service), label);
            s.voice_line[0] = '\0';
        }
        set_text(s.setup_line, sizeof(s.setup_line),
                 voice_problem != nullptr ? "The transcription details didn't work. See the page."
                                          : "Connected and saved! This hotspot closes in a minute.");
        set_text(s.result, sizeof(s.result),
                 voice_saved ? "Transcription set." : synced ? "Wi-Fi saved; clock synced." : "Wi-Fi saved.");
    });
    return voice_problem == nullptr;
}

// Runs the setup hotspot until it succeeds (plus a minute for the result
// page), is stopped, or times out. Returns true when a shutdown stopped it.
bool run_setup()
{
    link_start();  // esp_random() draws on RF noise while the radio runs
    char name[12] = "Pip-";
    for (int i = 0; i < 4; ++i) {
        name[4 + i] = random_char();
    }
    name[8] = '\0';
    char passphrase[16] = "";
    for (int i = 0, at = 0; i < 12; ++i) {
        if (i == 4 || i == 8) {
            passphrase[at++] = '-';
        }
        passphrase[at++] = random_char();
        passphrase[at] = '\0';
    }
    char pin[8];
    new_pin(pin, sizeof(pin));
    bool key_saved = false;
    bool wifi_saved = false;
    {
        Lock lock;
        key_saved = s_status.key_set;
        wifi_saved = s_status.wifi_saved;
    }
    link_hotspot(true, name, passphrase);
    portal_open(pin, key_saved, wifi_saved);
    update([&](Status &s) {
        s.activity = Activity::Setup;
        s.result[0] = '\0';
        set_text(s.hotspot, sizeof(s.hotspot), name);
        set_text(s.passphrase, sizeof(s.passphrase), passphrase);
        set_text(s.pin, sizeof(s.pin), pin);
        set_text(s.setup_line, sizeof(s.setup_line), "Waiting for your details on the page.");
    });
    wipe(passphrase, sizeof(passphrase));
    ESP_LOGI(kTag, "setup: hotspot up (WPA2; its name, passphrase and PIN are only on the screen); page at "
                   "http://192.168.4.1/");

    const int64_t opened = esp_timer_get_time();
    int64_t done_at = 0;
    bool shutdown = false;
    const char *ended = "timed out";
    while (true) {
        const int64_t now = esp_timer_get_time();
        if (done_at == 0 && now - opened > kSetupWindowUs) {
            update([](Status &s) { set_text(s.result, sizeof(s.result), "Wi-Fi setup timed out after 10 minutes."); });
            break;
        }
        if (done_at != 0 && now - done_at > kLingerUs) {
            ended = "done";
            break;
        }
        Command command;
        if (xQueueReceive(s_commands, &command, pdMS_TO_TICKS(100)) == pdTRUE) {
            if (command == Command::Shutdown) {
                shutdown = true;
                ended = "shut down";
                break;
            }
            if (command == Command::SetupStop) {
                ended = done_at != 0 ? "done" : "stopped";
                if (done_at == 0) {
                    update([](Status &s) { set_text(s.result, sizeof(s.result), "Wi-Fi setup stopped."); });
                }
                break;
            }
            if (command == Command::Forget) {
                run_forget();
            } else if (command == Command::ForgetNetwork) {
                run_forget_network();
            }
            // Sync, Setup, Portal, the survey and the check wait: setup sets the clock itself.
        }
        if (portal_take_pin_reset()) {
            new_pin(pin, sizeof(pin));
            portal_set_pin(pin);
            update([&](Status &s) {
                set_text(s.pin, sizeof(s.pin), pin);
                set_text(s.setup_line, sizeof(s.setup_line), "Too many wrong PINs. Use this new one.");
            });
        }
        Submission entered;
        if (portal_take(entered)) {
            if (try_submission(entered)) {
                done_at = esp_timer_get_time();
            }
            wipe(&entered, sizeof(entered));
        }
    }
    portal_close();
    link_hotspot(false);
    link_disconnect();
    link_stop();
    wipe(pin, sizeof(pin));
    update([](Status &s) {
        s.activity = Activity::Off;
        wipe(s.hotspot, sizeof(s.hotspot));
        wipe(s.passphrase, sizeof(s.passphrase));
        wipe(s.pin, sizeof(s.pin));
        s.setup_line[0] = '\0';
    });
    ESP_LOGI(kTag, "setup: hotspot off (%s)", ended);
    if (done_at != 0 && !shutdown) {
        send(Command::Transcribe);  // notes may have waited for the service just set
    }
    return shutdown;
}

// Joins the saved network and serves the phone page until it's stopped, goes
// unused for 10 minutes, or the network drops. Returns true when a shutdown
// stopped it.
bool run_portal()
{
    if (!store_has_wifi()) {
        update([](Status &s) {
            set_text(s.portal_line, sizeof(s.portal_line), "Set up Wi-Fi in Settings first, then try again.");
        });
        return false;
    }
    update([](Status &s) {
        s.activity = Activity::Portal;
        s.address[0] = '\0';
        s.portal_line[0] = '\0';
    });
    link_start();
    uint32_t took = 0;
    int reason = 0;
    int slot = -1;
    const bool joined = join_saved_retrying(took, reason, slot);
    if (!joined) {
        link_stop();
        update([&](Status &s) {
            s.activity = Activity::Off;
            std::snprintf(s.portal_line, sizeof(s.portal_line), "Couldn't join your Wi-Fi: %s.",
                          link_reason_text(reason));
        });
        ESP_LOGW(kTag, "phone page: couldn't join a saved network after %u ms (reason %d)",
                 static_cast<unsigned>(took), reason);
        return false;
    }
    char address[24];
    link_address(address, sizeof(address));
    char pin[8];
    new_pin(pin, sizeof(pin));
    editor_open(pin);
    update([&](Status &s) {
        set_text(s.address, sizeof(s.address), address);
        set_text(s.pin, sizeof(s.pin), pin);
    });
    ESP_LOGI(kTag, "phone page: open on the home network after %u ms (address and PIN only on the screen)",
             static_cast<unsigned>(took));
    sync_clock();  // online anyway
    fetch_weather();

    bool shutdown = false;
    const char *ended = "Closed.";
    while (true) {
        Command command;
        if (xQueueReceive(s_commands, &command, pdMS_TO_TICKS(250)) == pdTRUE) {
            if (command == Command::Shutdown) {
                shutdown = true;
                break;
            }
            if (command == Command::PortalStop) {
                break;
            }
            if (command == Command::Forget) {
                run_forget();
            } else if (command == Command::ForgetNetwork) {
                run_forget_network();
            } else if (command == Command::Sync) {
                sync_clock();
            } else if (command == Command::Transcribe) {
                transcribe_waiting();  // already joined
            }
            // Setup, the survey and the check wait until the phone page closes.
        }
        bool place_asked = false;
        char query[64];
        bool fahrenheit = false;
        {
            Lock lock;
            if (s_place_pending) {
                place_asked = true;
                set_text(query, sizeof(query), s_place_query);
                fahrenheit = s_place_fahrenheit;
            }
        }
        if (place_asked) {
            char result[80];
            const bool ok = set_place(query, fahrenheit, result, sizeof(result));
            {
                Lock lock;
                s_place_ok = ok;
                set_text(s_place_result, sizeof(s_place_result), result);
                s_place_pending = false;
            }
            xSemaphoreGive(s_place_done);
        }
        if (editor_take_pin_reset()) {
            new_pin(pin, sizeof(pin));
            editor_set_pin(pin);
            update([&](Status &s) { set_text(s.pin, sizeof(s.pin), pin); });
        }
        if (esp_timer_get_time() - editor_last_use_us() > kPortalIdleUs) {
            ended = "Closed after 10 quiet minutes.";
            break;
        }
        if (!link_connected()) {
            ended = "Closed: the Wi-Fi connection dropped.";
            break;
        }
    }
    editor_close();
    link_disconnect();
    link_stop();
    wipe(pin, sizeof(pin));
    update([&](Status &s) {
        s.activity = Activity::Off;
        s.address[0] = '\0';
        wipe(s.pin, sizeof(s.pin));
        set_text(s.portal_line, sizeof(s.portal_line), ended);
    });
    ESP_LOGI(kTag, "phone page: %s", ended);
    return shutdown;
}

void finish_shutdown()
{
    link_stop();
    s_abort = false;
    xSemaphoreGive(s_shutdown_done);
}

void task(void *)
{
    while (true) {
        Command command;
        xQueueReceive(s_commands, &command, portMAX_DELAY);
        switch (command) {
        case Command::Sync:
            if (!s_abort) {
                run_sync();
            }
            break;
        case Command::Setup:
            if (!s_abort && run_setup()) {
                finish_shutdown();
            }
            break;
        case Command::Portal:
            if (!s_abort && run_portal()) {
                finish_shutdown();
            }
            break;
        case Command::SetupStop:
        case Command::PortalStop:
            break;
        case Command::Forget:
            run_forget();
            break;
        case Command::ForgetNetwork:
            run_forget_network();
            break;
        case Command::Survey:
            if (!s_abort) {
                run_survey();
            }
            break;
        case Command::Check:
            if (!s_abort) {
                run_check();
            }
            break;
        case Command::Transcribe:
            if (!s_abort) {
                run_transcribe();
            }
            break;
        case Command::Listen:
            if (!s_abort && run_listen()) {
                finish_shutdown();
            }
            break;
        case Command::ListenStop:
        case Command::CaptureStart:
        case Command::CaptureStop:
            break;  // only meaningful while the listen job runs
        case Command::Shutdown:
            finish_shutdown();
            break;
        }
    }
}

}  // namespace

bool join_saved(uint32_t &took_ms, int &reason, int &slot, char *name, size_t name_size)
{
    WifiDetails saved[kMaxNetworks];
    int order[kMaxNetworks];
    int heard[kMaxNetworks];
    int count = 0;
    for (int s = 0; s < kMaxNetworks; ++s) {
        heard[s] = -128;
        if (store_load_network(s, saved[s])) {
            order[count++] = s;
        }
    }
    reason = 0;
    slot = -1;
    if (name != nullptr && name_size > 0) {
        name[0] = '\0';
    }
    if (count > 1) {
        // Which saved networks are here, and how strong. Hidden ones never
        // show: they're tried after, briefly.
        std::vector<Network> nearby(kSurveyMax);
        const int found = link_scan(nearby.data(), kSurveyMax);
        for (int i = 0; i < std::min(found, kSurveyMax); ++i) {
            for (int s = 0; s < kMaxNetworks; ++s) {
                if (saved[s].ssid[0] != '\0' && std::strcmp(nearby[i].ssid, saved[s].ssid) == 0) {
                    heard[s] = std::max<int>(heard[s], nearby[i].rssi);
                }
            }
        }
        std::sort(order, order + count, [&](int a, int b) {
            return heard[a] != heard[b] ? heard[a] > heard[b] : store_network_used(a) > store_network_used(b);
        });
    }
    const int64_t start = esp_timer_get_time();
    for (int i = 0; i < count && slot < 0 && !s_abort; ++i) {
        const int s = order[i];
        const uint32_t timeout = count == 1 ? kJoinTimeoutMs : heard[s] > -128 ? 12000 : 6000;
        uint32_t took = 0;
        if (link_connect(saved[s], timeout, &s_abort, took, reason)) {
            slot = s;
            store_mark_used(s);
            if (name != nullptr) {
                set_text(name, name_size, saved[s].ssid);
            }
        }
    }
    took_ms = static_cast<uint32_t>((esp_timer_get_time() - start) / 1000);
    wipe(saved, sizeof(saved));
    return slot >= 0;
}

esp_err_t start()
{
    s_lock = xSemaphoreCreateMutex();
    s_commands = xQueueCreate(8, sizeof(Command));
    s_shutdown_done = xSemaphoreCreateBinary();
    s_place_done = xSemaphoreCreateBinary();
    diagnose_init();
    const esp_err_t result = store_init();
    if (result == ESP_OK) {
        char key[200];
        const bool key_set = store_load_key(key, sizeof(key));
        char hint[12] = "";
        if (key_set) {
            key_hint(key, hint, sizeof(hint));
        }
        wipe(key, sizeof(key));
        char base[96];
        char label[48] = "";
        if (store_load_service(base, sizeof(base))) {
            service_label(base, label, sizeof(label));
        }
        const int64_t synced_at = store_synced_at();
        char place[64];
        double latitude = 0;
        double longitude = 0;
        store_load_place(place, sizeof(place), latitude, longitude);
        const bool fahrenheit = store_fahrenheit();
        char zone_name[48];
        char zone_rule[64];
        bool twelve_hour = false;
        if (store_load_zone(zone_name, sizeof(zone_name), zone_rule, sizeof(zone_rule), twelve_hour) &&
            !check_zone(zone_name, zone_rule)) {
            zone_name[0] = '\0';  // stored by a build that accepted more: ignore it
            zone_rule[0] = '\0';
        }
        int birthday_month = 0;
        int birthday_day = 0;
        store_load_birthday(birthday_month, birthday_day);
        update([&](Status &s) {
            set_text(s.place, sizeof(s.place), place);
            s.birthday_month = birthday_month;
            s.birthday_day = birthday_day;
            s.fahrenheit = fahrenheit;
            set_text(s.zone_name, sizeof(s.zone_name), zone_name);
            set_text(s.zone_rule, sizeof(s.zone_rule), zone_rule);
            s.twelve_hour = twelve_hour;
            s.ready = true;
            show_networks(s);
            s.key_set = key_set;
            set_text(s.key_hint, sizeof(s.key_hint), hint);
            set_text(s.voice_service, sizeof(s.voice_service), label);
            s.synced_at = synced_at;
        });
        if (store_is_open()) {
            char names[kMaxNetworks][33];
            const int networks = store_network_names(names);
            ESP_LOGI(kTag, "encrypted storage open: %d network%s saved, key %s", networks, networks == 1 ? "" : "s",
                     key_set ? "set" : "not set");
        }
    }
    xTaskCreate(task, "net", 10240, nullptr, 4, nullptr);  // room for TLS
    return result;
}

Status status()
{
    Lock lock;
    return s_status;
}

void request_sync()
{
    send(Command::Sync);
}

void request_setup()
{
    send(Command::Setup);
}

void request_setup_stop()
{
    send(Command::SetupStop);
}

void request_forget()
{
    send(Command::Forget);
}

void request_portal()
{
    send(Command::Portal);
}

void request_portal_stop()
{
    send(Command::PortalStop);
}

void request_forget_network(int slot)
{
    s_forget_slot = slot;
    send(Command::ForgetNetwork);
}

void request_survey()
{
    send(Command::Survey);
}

void request_check()
{
    send(Command::Check);
}

void request_transcribe()
{
    send(Command::Transcribe);
}

void request_listen(int channel)
{
    s_listen_pin = channel >= kHopFirst && channel <= kHopLast ? channel : 0;
    send(Command::Listen);
}

void request_listen_stop()
{
    send(Command::ListenStop);
}

void request_capture_start(CaptureFilter filter, int notable_index)
{
    s_capture_filter = static_cast<int>(filter);
    s_capture_index = notable_index;
    send(Command::CaptureStart);
}

void request_capture_stop()
{
    send(Command::CaptureStop);
}

void set_capture_time(int64_t offset_seconds)
{
    capture_set_wall_offset(offset_seconds);
}

Listening listening()
{
    Lock lock;
    return s_listening;
}

void set_voice_hooks(const VoiceHooks &hooks)
{
    s_voice = hooks;
}

Survey survey()
{
    Lock lock;
    return s_survey;
}

void set_page_hooks(const PageHooks &hooks)
{
    editor_set_hooks(hooks);
}

void shutdown(uint32_t timeout_ms)
{
    if (s_commands == nullptr) {
        return;
    }
    s_abort = true;
    xQueueReset(s_commands);  // drop anything still waiting
    send(Command::Shutdown);
    if (xSemaphoreTake(s_shutdown_done, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
        ESP_LOGW(kTag, "Wi-Fi didn't stop within %u ms", static_cast<unsigned>(timeout_ms));
    }
}

bool take_weather(std::string &json, bool &fahrenheit)
{
    Lock lock;
    if (!s_weather_ready) {
        return false;
    }
    s_weather_ready = false;
    json = std::move(s_weather_json);
    s_weather_json.clear();
    fahrenheit = s_weather_fahrenheit;
    return true;
}

bool page_set_place(const char *query, bool fahrenheit, char *label, size_t size, uint32_t wait_ms)
{
    {
        Lock lock;
        if (s_place_pending) {
            std::snprintf(label, size, "Pip is still looking up the last place.");
            return false;
        }
        xSemaphoreTake(s_place_done, 0);  // drop a stale answer
        set_text(s_place_query, sizeof(s_place_query), query);
        s_place_fahrenheit = fahrenheit;
        s_place_pending = true;
    }
    if (xSemaphoreTake(s_place_done, pdMS_TO_TICKS(wait_ms)) != pdTRUE) {
        std::snprintf(label, size, "Pip is still looking. Reload the page in a moment.");
        return false;
    }
    Lock lock;
    std::snprintf(label, size, "%s", s_place_result);
    return s_place_ok;
}

bool page_set_zone(const char *name, const char *rule, bool twelve_hour)
{
    if (!check_zone(name, rule)) {
        ESP_LOGW(kTag, "time zone from the phone page refused: not a name and rule Pip can use");
        return false;
    }
    if (store_save_zone(name, rule, twelve_hour) != ESP_OK) {
        ESP_LOGW(kTag, "time zone from the phone page not saved");
        return false;
    }
    update([&](Status &s) {
        set_text(s.zone_name, sizeof(s.zone_name), name);
        set_text(s.zone_rule, sizeof(s.zone_rule), rule);
        s.twelve_hour = twelve_hour;
    });
    ESP_LOGI(kTag, "time zone set from the phone page");
    return true;
}

bool page_set_birthday(int month, int day)
{
    // The date itself is personal: the log says only that it changed.
    if (!check_birthday(month, day)) {
        ESP_LOGW(kTag, "birthday from the phone page refused: not a date");
        return false;
    }
    if (store_save_birthday(month, day) != ESP_OK) {
        ESP_LOGW(kTag, "birthday from the phone page not saved");
        return false;
    }
    update([&](Status &s) {
        s.birthday_month = month;
        s.birthday_day = day;
    });
    ESP_LOGI(kTag, "birthday %s from the phone page", month != 0 ? "set" : "cleared");
    return true;
}

void page_set_update(int percent, const char *version)
{
    update([&](Status &s) {
        s.update_percent = static_cast<int8_t>(percent);
        set_text(s.update_version, sizeof(s.update_version), version);
    });
}

void page_request_restart()
{
    s_restart = true;
}

bool take_restart()
{
    return s_restart.exchange(false);
}

Settings saved_settings()
{
    Settings settings;
    store_load_place(settings.place, sizeof(settings.place), settings.latitude, settings.longitude);
    settings.fahrenheit = store_fahrenheit();
    store_load_zone(settings.zone_name, sizeof(settings.zone_name), settings.zone_rule, sizeof(settings.zone_rule),
                    settings.twelve_hour);
    store_load_birthday(settings.birthday_month, settings.birthday_day);
    return settings;
}

esp_err_t restore_settings(const Settings &settings)
{
    esp_err_t result = ESP_OK;
    if (settings.place[0] != '\0') {
        result = store_save_place(settings.place, settings.latitude, settings.longitude);
    }
    store_set_fahrenheit(settings.fahrenheit);
    if (result == ESP_OK && check_zone(settings.zone_name, settings.zone_rule)) {
        result = store_save_zone(settings.zone_name, settings.zone_rule, settings.twelve_hour);
    }
    // Like the place and the zone, a backup without a birthday keeps the one set.
    if (result == ESP_OK && settings.birthday_month != 0 &&
        check_birthday(settings.birthday_month, settings.birthday_day)) {
        result = store_save_birthday(settings.birthday_month, settings.birthday_day);
    }
    ESP_LOGI(kTag, "settings restored from a backup: %s", esp_err_to_name(result));
    return result;
}

bool take_clock(int64_t &epoch, uint32_t &at_ms)
{
    Lock lock;
    if (!s_clock_ready) {
        return false;
    }
    s_clock_ready = false;
    epoch = s_clock_epoch;
    at_ms = s_clock_at_ms;
    return true;
}

}  // namespace pip::net
