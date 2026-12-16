#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "esp_err.h"
#include "pip/net/pcap.h"
#include "pip/net/status.h"
#include "pip/net/survey.h"

// Shared between the parts of pip_net; not part of its interface.
namespace pip::net {

// --- credentials.cpp: the encrypted store ---------------------------------------

struct WifiDetails {
    char ssid[33];
    char password[65];
};

// At boot: opens the encrypted partition where this unit's HMAC key already
// exists in BLOCK_KEY5. Without one it opens nothing, and reads find nothing
// saved, until the first deliberate save (a network, the bridge, a place, a
// time zone, a birthday or the units). That save erases the plain-text nvs
// partition and lets ESP-IDF burn the key (permanent; the user's choice for
// release, 2026-12-15). Fails only when BLOCK_KEY5 holds some other key.
// Needs CONFIG_NVS_ENCRYPTION, the HMAC scheme and key ID 5.
esp_err_t store_init();
bool store_is_open();  // something has been saved on this unit (its key exists)
// The saved networks, in slots 0 to kMaxNetworks - 1 (status.h).
bool store_load_network(int slot, WifiDetails &out);
int store_network_names(char (&names)[kMaxNetworks][33]);  // "" for an empty slot; returns how many
bool store_has_wifi();
// Adds a network: the same name replaces its slot, else a free one, else the
// one joined longest ago. `slot` gets where it went.
esp_err_t store_add_wifi(const WifiDetails &wifi, int &slot);
esp_err_t store_forget_network(int slot);
uint32_t store_network_used(int slot);  // larger: joined more recently
void store_mark_used(int slot);
// The transcription key: an OpenAI API key or a bridge token (kept under its
// first name, openai_key), and the service's base URL beside it, so
// forgetting removes both.
bool store_load_key(char *out, size_t size);
esp_err_t store_save_key(const char *key);
bool store_load_service(char *base, size_t size);
esp_err_t store_save_service(const char *base);
esp_err_t store_forget();  // every network, the key and the service
int64_t store_synced_at();
void store_set_synced_at(int64_t epoch);
// The weather place and units (namespace "env"; not secret).
bool store_load_place(char *label, size_t size, double &latitude, double &longitude);
esp_err_t store_save_place(const char *label, double latitude, double longitude);
bool store_fahrenheit();
void store_set_fahrenheit(bool fahrenheit);
// The time zone and clock style (namespace "env"; not secret).
bool store_load_zone(char *name, size_t name_size, char *rule, size_t rule_size, bool &twelve_hour);
esp_err_t store_save_zone(const char *name, const char *rule, bool twelve_hour);
// The user's birthday (namespace "env"; not secret, but personal: never
// logged). 0 and 0 when none, or when what's stored isn't a date.
void store_load_birthday(int &month, int &day);
esp_err_t store_save_birthday(int month, int day);  // 0, 0 clears it

// --- fetch.cpp ----------------------------------------------------------------------

// HTTPS GET with the certificate bundle. True for a 200 with a body of at
// most max_bytes; status is the HTTP status (0 when nothing came back).
bool https_get(const std::string &url, size_t max_bytes, std::string &body, int &status);

// --- transcribe.cpp: voice notes to the transcription service ------------------------

enum class Sent : uint8_t { Done, Refused, Unreachable, Failed, Stopped };
// Checks the key with GET {base}/v1/models. status is the HTTP status (0: none).
Sent check_service_key(const char *base, const char *key, int &status);
// Sends one note (a WAV on the card) to {base}/v1/audio/transcriptions and
// reads its text back. Stops between chunks once *abort is true.
Sent upload_note(const char *base, const char *key, const char *path, const volatile bool *abort, std::string &text,
                 int &status);

// --- link.cpp: the Wi-Fi driver and the station ---------------------------------

// Starts Wi-Fi in station mode (initialising the driver the first time), with
// its configuration kept in RAM.
void link_start();
void link_stop();  // radio off
// Starts Wi-Fi with no station or hotspot (nothing transmits), for listening.
void link_listen_mode();
// Joins the network; false after timeout_ms, or as soon as *abort turns true.
// reason is the last disconnect reason (wifi_err_reason_t) on failure.
bool link_connect(const WifiDetails &wifi, uint32_t timeout_ms, const volatile bool *abort, uint32_t &took_ms,
                  int &reason);
void link_disconnect();
bool link_connected();
// The station's IPv4 address as text, or "" when it has none.
void link_address(char *out, size_t size);
// The hotspot alongside the station (APSTA), or station only.
void link_hotspot(bool on, const char *name = nullptr, const char *passphrase = nullptr);
// A short sentence for a disconnect reason, without the network's name.
const char *link_reason_text(int reason);
// Scans every channel, hidden networks included: fills up to `max`, strongest
// first, and returns how many were heard (-1 when the scan failed).
int link_scan(Network *out, int max);
// While joined: the access point's signal and channel.
bool link_signal(int8_t &rssi, uint8_t &channel);
// While joined: the router's and the main DNS server's addresses as text ("" when unknown).
void link_details(char *gateway, char *dns, size_t size);

// --- listening.cpp: promiscuous receive into the tally (pip/net/listen.h) ---------

struct Listening;
// Clears the tally and starts listening on `channel`.
void listen_start(int channel);
bool listen_tune(int channel);
// The radio leaves `channel` after `ms` there.
void listen_dwell_done(int channel, uint32_t ms);
// The tally's counts so far, its event count and the networks it had no room for.
void listen_snapshot(Listening &out, uint32_t &events, uint32_t &overflow);
void listen_stop();  // radio off
// The BSSID behind the index-th notable row of the last snapshot, for a
// one-network capture. The address never leaves pip_net. False when out of range.
bool listen_capture_target(int index, uint8_t out[6]);
// Decodes any stashed Pwnagotchi candidate frames (plan §4.2, Stage 2). Call
// from the service task between dwells, never the receive callback.
void pwn_drain();
// Distinct Pwnagotchi peers heard this session, for the Listen snapshot.
uint16_t pwn_seen();

// --- capture.cpp: PCAP capture to the card (device only) --------------------------

// What a capture has written so far, for the Listen view.
struct CaptureStatus {
    bool active = false;
    CaptureFilter filter = CaptureFilter::All;
    uint8_t channel = 0;    // the pinned channel, 0 while hopping
    uint32_t records = 0;   // frames written
    uint32_t dropped = 0;   // frames the ring had no room for
    uint64_t bytes = 0;     // bytes on the card this session
    uint16_t files = 0;     // files this session (rotation)
    bool error = false;     // a write failed; the capture stopped itself
};
// Starts a capture under `dir` (made if missing). `filter` chooses frames;
// `target` is the BSSID for CaptureFilter::OneNetwork (ignored otherwise);
// `channel` is the pinned channel for the status (0 while hopping). False when
// it can't allocate the ring or open the first file.
bool capture_start(const char *dir, CaptureFilter filter, const uint8_t target[6], int channel);
// A frame from the receive callback (the 802.11 frame without its FCS). Cheap
// and lock-free: filters, then copies into the ring. A no-op when not capturing.
void capture_feed(const uint8_t *frame, size_t length, int channel, int rssi, int64_t time_us);
void capture_tune(int channel);  // the radio moved to `channel` (for the status)
void capture_stop();             // flush, close, free
bool capturing();
void capture_status(CaptureStatus &out);
void capture_set_wall_offset(int64_t offset_seconds);  // epoch seconds = uptime + this

// --- portal.cpp: the setup page and the captive DNS ----------------------------

enum class SetupPhase : uint8_t { Waiting, Connecting, Connected, Failed };

// What the setup page sends. An empty Wi-Fi name keeps the saved networks;
// the service and key are for transcription (both optional).
struct Submission {
    WifiDetails wifi;
    char service[96];
    char key[200];
};

// Starts the web server and the DNS responder on the hotspot. key_saved
// changes the key field's hint; with wifi_saved the Wi-Fi fields may stay
// empty.
void portal_open(const char *pin, bool key_saved, bool wifi_saved);
void portal_close();
// What the page says next (and, after a success, the key's hint).
void portal_set_phase(SetupPhase phase, const char *detail, const char *key_hint);
// True once per submission with a correct PIN; the caller wipes `out`.
bool portal_take(Submission &out);
// True once after too many wrong PINs; the caller shows a new PIN.
bool portal_take_pin_reset();
void portal_set_pin(const char *pin);

// --- editor.cpp: the phone page on the home network -----------------------------

struct PageHooks;
void editor_set_hooks(const PageHooks &hooks);
// Starts the web server and mDNS (pip.local).
void editor_open(const char *pin);
void editor_close();
bool editor_take_pin_reset();  // true once after too many wrong PINs
void editor_set_pin(const char *pin);
int64_t editor_last_use_us();  // esp_timer time of the last request

// --- service.cpp, for the check ---------------------------------------------------

// Joins the best saved network: those a scan hears, strongest first, then the
// rest (hidden ones don't show in scans). No scan with one network saved.
// `slot` gets the network joined, and `name` its name when given.
bool join_saved(uint32_t &took_ms, int &reason, int &slot, char *name = nullptr, size_t name_size = 0);

// --- diagnose.cpp: the connection check ----------------------------------------------

void diagnose_init();
// Runs the check's steps with the radio started, updating diagnosis() as it goes.
void diagnose(const volatile bool *abort);

// --- service.cpp, for the phone page ------------------------------------------------

// Finds a place by name for the weather and saves it with the units, then
// fetches its weather. Runs on the service task while the phone page is open;
// the web server waits up to wait_ms. label gets the place found, or why not.
bool page_set_place(const char *query, bool fahrenheit, char *label, size_t size, uint32_t wait_ms);
// Saves the time zone and clock style from the phone page (checked with
// check_zone()). True when stored.
bool page_set_zone(const char *name, const char *rule, bool twelve_hour);
// Saves (or, with 0 and 0, clears) the user's birthday from the phone page,
// checked with check_birthday(). True when stored.
bool page_set_birthday(int month, int day);
// A firmware upload's progress for Pip's screen (-1: none), and the request
// to restart once it's installed.
void page_set_update(int percent, const char *version);
void page_request_restart();

}  // namespace pip::net
