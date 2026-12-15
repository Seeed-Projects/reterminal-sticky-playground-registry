#pragma once

#include <cstddef>
#include <cstdint>

#include "pip/net/pcap.h"

// The Wi-Fi tool's listening view (docs/ARCHITECTURE_PLAN.md §4.3): Pip
// listens without sending, hopping channels 1 to 11 (next_hop_channel()) or staying on one, and
// tallies what it hears: how busy each channel is, deauth and disassoc frames
// per network (with bursts), and EAPOL frames (with four-way handshakes).
// Plain data with no ESP-IDF dependency, so the UI and the host tests use it
// as is. Network names appear on Pip's own screen only: never in logs,
// backups or the phone page. Addresses stay inside the tally.
namespace pip::net {

inline constexpr int kHopFirst = 1;
inline constexpr int kHopLast = 11;
inline constexpr int kChannelSlots = 15;  // indexed by channel number; 0 and 12-14 unused while hopping
// The order Pip hops in: five channels at a time round 1-11, so 1, 6, 11, 5,
// 10, 4, 9, 3, 8, 2, 7. Against a device sweeping 1-11 in plain order (or
// backwards) at the same pace, the gap between the two changes every step,
// so they share a channel once a sweep. In plain order they could stay a
// fixed gap apart: a lab peer sweeping every 250 ms took up to 42 s to find
// (2026-11-19). The busy channels 1, 6 and 11 also come first.
inline constexpr int kHopStep = 5;
// The channel after `channel` in the hop order.
constexpr int next_hop_channel(int channel)
{
    return (channel - kHopFirst + kHopStep) % (kHopLast - kHopFirst + 1) + kHopFirst;
}
inline constexpr uint32_t kListenMaxS = 10 * 60;  // a session stops by itself after this long
inline constexpr uint32_t kBurstWindowMs = 10000;
inline constexpr int kBurstFrames = 10;           // deauth or disassoc frames for one network in a window
inline constexpr uint32_t kHandshakeWindowMs = 5000;

// A network something happened on, for the screen.
struct NotableNetwork {
    char ssid[33] = "";      // "" when hidden, or never heard beaconing
    uint8_t channel = 0;     // from its beacons, else where Pip heard it
    int8_t rssi = 0;         // the strongest frame heard from it, in dBm
    uint16_t deauth = 0;     // deauth frames naming it
    uint16_t disassoc = 0;   // disassoc frames naming it
    uint16_t most = 0;       // the most deauth and disassoc frames in one burst window
    uint16_t eapol = 0;      // EAPOL frames
    uint16_t handshakes = 0; // four-way handshakes heard (message 1 and 2 at least)
};

// One listening session as the UI sees it.
struct Listening {
    static constexpr int kNotable = 6;

    uint32_t revision = 0;  // changes whenever anything below does; 0: never listened
    bool running = false;
    bool capped = false;    // stopped by itself after kListenMaxS
    uint8_t pinned = 0;     // the one channel Pip stays on; 0 while hopping
    uint32_t seconds = 0;   // listened so far
    uint32_t frames = 0;    // every good frame heard
    uint16_t networks = 0;  // heard beaconing
    uint32_t deauth = 0;
    uint32_t disassoc = 0;
    uint32_t eapol = 0;
    uint16_t handshakes = 0;
    uint16_t bursts = 0;    // windows where one network got kBurstFrames or more
    uint16_t pwn_seen = 0;  // distinct Pwnagotchi peers heard this session (plan §4.2, Stage 2)
    // Frames a second while tuned to each channel (smoothed over a few
    // visits), and the networks beaconing on it.
    uint16_t rate[kChannelSlots] = {};
    uint16_t networks_on[kChannelSlots] = {};
    // Those with deauth, disassoc or EAPOL frames: bursts first, then the most frames.
    int notable_count = 0;
    NotableNetwork notable[kNotable];

    // PCAP capture to the card (plan §4.3). Addresses never leave pip_net, so a
    // one-network capture is chosen by a notable row's index, not its address.
    bool capturing = false;
    CaptureFilter capture_filter = CaptureFilter::All;
    uint8_t capture_channel = 0;    // the pinned channel, 0 while hopping
    uint32_t capture_records = 0;   // frames written
    uint32_t capture_dropped = 0;   // frames the ring had no room for
    uint64_t capture_bytes = 0;     // bytes on the card this session
    uint16_t capture_files = 0;     // files this session (rotation)
    bool capture_error = false;     // a write failed; the capture stopped itself
};

// A Pwnagotchi heard while listening (plan §4.2, Stage 2), sanitized for the
// shared encounter journal: the full identity never leaves pip_net, only this
// 64-bit hash of it and the agent's name. Drained by main through
// take_pwn_sightings().
struct PwnSighting {
    uint64_t peer_id = 0;   // pip::social::pwn::identity_id() of the 64-hex identity
    char name[33] = "";     // the Pwnagotchi's name, or "" when it sends none
    int8_t rssi = -128;     // strongest frame heard from it, in dBm
};

// Which message of the four-way handshake an EAPOL-Key frame is: 1 to 4, or
// 0 for another EAPOL frame (a group key, EAP, start). `body` is what follows
// the LLC/SNAP header.
int handshake_message(const uint8_t *body, size_t length);

// The tally behind a session. Fed from the radio's receive callback, so it
// never allocates; trivially copyable, so the service can copy it under a
// lock and fill a Listening from the copy.
class ListenTally {
public:
    static constexpr int kMaxNetworks = 64;

    void reset();
    // A good frame as received: the 802.11 header onward, without the FCS.
    // `channel` is where the radio was tuned; `now_ms` any running clock.
    void feed(const uint8_t *frame, size_t length, int channel, int rssi, uint32_t now_ms);
    // The radio leaves `channel` after `ms` there: the frames since it
    // arrived become that channel's rate.
    void dwell_done(int channel, uint32_t ms);
    // Changes when something worth showing at once happens: a network's first
    // deauth or disassoc, a burst, a handshake.
    uint32_t events() const { return events_; }
    uint32_t frames() const { return frames_; }
    uint16_t networks() const;  // heard beaconing
    // The snapshot's counts (not revision, running, capped, pinned or seconds,
    // and not the capture fields, which the service fills).
    void fill(Listening &out) const;
    // The BSSIDs behind the notable rows, in fill()'s order, up to `max`;
    // returns how many. For a one-network capture; the addresses stay here.
    int notable_bssids(uint8_t out[][6], int max) const;
    // The BSSIDs of every network heard beaconing, up to `max`; returns how
    // many. For counting networks new to Pip (pip/net/survey.h's Seen); like
    // the survey, the addresses reach main but never the screen, a log or a backup.
    int beaconing_bssids(uint8_t out[][6], int max) const;
    // Networks the table had no room for.
    uint32_t overflow() const { return overflow_; }

private:
    struct Entry {
        uint8_t bssid[6];
        char ssid[33];
        bool beaconing;
        uint8_t channel;
        int8_t rssi;
        uint32_t last_ms;
        uint16_t deauth, disassoc, eapol, handshakes, most;
        uint32_t window_ms;      // the burst window's start
        uint16_t window_count;
        bool window_counted;     // this window is already a burst
        uint32_t handshake_ms;   // the handshake window's start
        uint8_t messages;        // bit n-1 for message n, within that window
        bool handshake_counted;
    };

    // Fills `out` with the notable entries in display order (bursts first,
    // then handshakes, then most frames) and returns how many.
    int select_notable(const Entry *out[kMaxNetworks]) const;
    Entry *find(const uint8_t bssid[6]);
    // Finds or adds an entry; nullptr when the table is full of networks with
    // something to show. A newcomer replaces the quietest beacon-only entry.
    Entry *claim(const uint8_t bssid[6], int channel, int rssi, uint32_t now_ms);
    void note_beacon(const uint8_t *frame, size_t length, int channel, int rssi, uint32_t now_ms);
    void note_leave(const uint8_t *frame, bool deauth, int channel, int rssi, uint32_t now_ms);
    void note_data(const uint8_t *frame, size_t length, int channel, int rssi, uint32_t now_ms);

    Entry entries_[kMaxNetworks];
    int count_ = 0;
    uint32_t overflow_ = 0;
    uint32_t forgotten_ = 0;  // beaconing networks the table let go of for newcomers
    uint32_t frames_ = 0;
    uint32_t deauth_ = 0, disassoc_ = 0, eapol_ = 0;
    uint16_t handshakes_ = 0, bursts_ = 0;
    uint32_t events_ = 0;
    uint32_t dwell_frames_[kChannelSlots] = {};
    uint32_t rate_x16_[kChannelSlots] = {};  // smoothed frames a second, times 16
    bool rated_[kChannelSlots] = {};
};

}  // namespace pip::net
