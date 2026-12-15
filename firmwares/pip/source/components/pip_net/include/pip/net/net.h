#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "esp_err.h"
#include "pip/net/listen.h"
#include "pip/net/settings.h"
#include "pip/net/status.h"
#include "pip/net/survey.h"

// Pip's network service (docs/ARCHITECTURE_PLAN.md §3.13 and §3.15):
//   - the setup hotspot, which takes the home Wi-Fi details and, optionally,
//     the transcription key, with a captive page that phones open by themselves;
//   - encrypted storage for those details (the default nvs partition, keys
//     derived from the HMAC key in eFuse BLOCK_KEY5);
//   - short online jobs: join the best of up to four saved networks, set the
//     clock over SNTP, then switch the radio off again;
//   - the Wi-Fi tool: a survey of nearby networks, a connection check, and
//     listening without sending (channel activity, deauth, handshakes);
//   - the phone page: on the home network, at http://pip.local, a PIN-protected
//     editor for notes and lists, the weather's place and the time zone,
//     voice notes to play and download, books for the Reader, pictures and
//     the sleep screen, backup and restore, and firmware upload;
//   - the weather, from Open-Meteo for that place, fetched while online;
//   - voice notes, sent to the transcription service (the user's bridge or
//     OpenAI) while online, their text handed back.
// One task owns Wi-Fi. The UI sends requests and reads status snapshots.
// Nothing here logs or returns over the phone page a secret, a network's name
// or an address. Network names reach Pip's own screen only: saved ones in
// Settings, nearby ones in the Wi-Fi tool.
namespace pip::net {

// How the phone page reaches Pip's data. All run on the web server's task;
// the caller makes them safe alongside the UI.
struct PageHooks {
    std::string (*read)() = nullptr;  // the notes as JSON; empty when busy
    // Applies one edit (JSON from the page). False when refused or busy;
    // otherwise `notes` gets the notes after it.
    bool (*edit)(const std::string &edit, std::string &notes) = nullptr;
    std::string (*backup)() = nullptr;  // a backup file (pip/backup/backup.h); empty on failure
    // Checks a backup and hands it to the main loop, which restores it and
    // restarts. False, with a sentence in `problem`, when it's refused.
    bool (*restore)(const std::string &backup, std::string &problem) = nullptr;
    // Voice notes: the list as JSON, a note's file path ("" when it isn't
    // there or the name isn't a voice note's), deleting one, and saving a
    // transcribed one's text into Notes.
    std::string (*voice_list)() = nullptr;
    std::string (*voice_path)(const std::string &name) = nullptr;
    bool (*voice_delete)(const std::string &name) = nullptr;
    bool (*voice_note)(const std::string &name) = nullptr;
    // A transcribed note's items onto a list (by title; a new one when none
    // has it). False with a sentence in `problem` when they weren't added.
    bool (*voice_add)(const std::string &name, const std::string &list, const std::vector<std::string> &items,
                      std::string &problem) = nullptr;
    // Books on the card (pip/books): the list as JSON; a book arriving, its
    // `size` bytes pulled from `receive` (which fills up to `room` bytes and
    // returns how many, or <= 0 when the upload stopped), kept under the name
    // put in `saved`; deleting one. False with a sentence in `problem` when
    // refused; nothing is left on the card then.
    std::string (*books_list)() = nullptr;
    bool (*book_upload)(const std::string &name, size_t size, int (*receive)(void *context, uint8_t *into, size_t room),
                        void *context, std::string &saved, std::string &problem) = nullptr;
    bool (*book_delete)(const std::string &name, std::string &problem) = nullptr;
    // Pictures on the card (pip/images, plan §4.5): the list as JSON (with
    // the sleep screen's choice); a picture arriving whole (a .p2b the page
    // made), kept under the name put in `saved`; a picture's file; deleting
    // one; and the sleep screen's choice ("pip", "picture" or "both").
    std::string (*pictures_list)() = nullptr;
    bool (*picture_upload)(const std::string &name, const std::string &bytes, std::string &saved,
                           std::string &problem) = nullptr;
    bool (*picture_read)(const std::string &name, std::string &bytes) = nullptr;
    bool (*picture_delete)(const std::string &name, std::string &problem) = nullptr;
    bool (*picture_sleep)(const std::string &show, const std::string &picture, std::string &problem) = nullptr;
    // Captures on the card (pip/capture, plan §4.3): the list as JSON (name,
    // size, modified time); a capture's file path ("" when it isn't there or
    // the name isn't a capture's); deleting one. The files hold other devices'
    // traffic, so they stay behind the page's PIN and never leave it by name.
    std::string (*captures_list)() = nullptr;
    std::string (*capture_path)(const std::string &name) = nullptr;
    bool (*capture_delete)(const std::string &name) = nullptr;
};
void set_page_hooks(const PageHooks &hooks);

// How the service reaches the voice notes on the card, from its own task;
// the caller makes them safe alongside the UI.
struct VoiceHooks {
    // The notes still without text, oldest first (file names).
    std::vector<std::string> (*waiting)() = nullptr;
    // A note's path, held until done() so nothing deletes it meanwhile; ""
    // when it's gone.
    std::string (*claim)(const std::string &name) = nullptr;
    // Lets go of a claimed note; when `ok`, `text` is its transcript.
    void (*done)(const std::string &name, bool ok, const std::string &text) = nullptr;
};
void set_voice_hooks(const VoiceHooks &hooks);

// The settings a backup carries, read from and written to the store.
Settings saved_settings();
esp_err_t restore_settings(const Settings &settings);

// True once after a firmware upload installed an image: the caller saves
// everything and restarts into it.
bool take_restart();

// Opens the encrypted storage and starts the service task. Wi-Fi stays off
// until a job needs it.
esp_err_t start();
Status status();

void request_sync();        // join the saved network, set the clock, fetch the weather, send voice notes, radio off
void request_setup();       // open the setup hotspot for up to 10 minutes
void request_setup_stop();
void request_forget();      // erase the saved Wi-Fi details and the key
void request_portal();      // join Wi-Fi and serve the phone page (10 quiet minutes at most)
void request_portal_stop();
void request_forget_network(int slot);  // one saved network (Status::networks)
void request_survey();      // scan every channel once
void request_check();       // the connection check (diagnosis() shows its steps)
void request_transcribe();  // join Wi-Fi and send the waiting voice notes, if there are any and a service is set
// Listen without sending for up to kListenMaxS: hopping channels 1 to 11
// (channel 0), or staying on one. While listening, a new channel moves it.
void request_listen(int channel = 0);
void request_listen_stop();
// While listening, capture frames to the card as PCAP (plan §4.3). `filter`
// chooses frames; for CaptureFilter::OneNetwork, `notable_index` is the row in
// listening().notable to capture (the address stays inside pip_net).
void request_capture_start(CaptureFilter filter, int notable_index = -1);
void request_capture_stop();
// The wall clock for capture timestamps: epoch seconds = device uptime + this.
void set_capture_time(int64_t offset_seconds);

// The last survey, and the connection check as it stands.
Survey survey();
Diagnosis diagnosis();
Listening listening();  // the session running, or the last one (revision 0: none yet)

// Drains Pwnagotchi peers heard since the last call (plan §4.2, Stage 2), for
// main to fold into the shared encounter journal. Each distinct peer is
// reported once per listening session. Copies up to `max` into `out`; returns
// how many. The full identity stays inside pip_net; only the hash and name leave.
size_t take_pwn_sightings(PwnSighting *out, size_t max);

// The BSSIDs of the networks heard beaconing in the running listen session, for
// main to count the ones new to Pip against the shared Seen store (plan §4.3).
// Copies up to `max` into `out`; returns how many. As with the survey, the
// addresses reach main but never the screen, a log or a backup.
size_t listen_networks(uint8_t out[][6], size_t max);

// Stops whatever is running and switches Wi-Fi off, waiting up to timeout_ms.
void shutdown(uint32_t timeout_ms);

// A completed SNTP sync: UTC epoch seconds at monotonic time at_ms
// (esp_timer milliseconds). True once per sync.
bool take_clock(int64_t &epoch, uint32_t &at_ms);

// A fetched Open-Meteo forecast (JSON) and when it arrived (epoch seconds, or
// 0 if the clock wasn't set). True once per fetch.
bool take_weather(std::string &json, bool &fahrenheit);

}  // namespace pip::net
