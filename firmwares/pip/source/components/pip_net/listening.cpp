// Listening on the device (plan §3.7's Listen-hop and Listen-pinned leases,
// §4.3's channel activity, deauth detection and EAPOL awareness): the radio
// with no station or hotspot, so it never transmits, and promiscuous receive
// for management and data frames. The receive callback runs on the Wi-Fi
// task and only feeds the tally (pip/net/listen.h), under a spinlock; the
// service task tunes the channels and copies the tally for the UI.
#include <atomic>
#include <cstdio>
#include <cstring>

#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "internal.h"
#include "pip/net/listen.h"
#include "pip/social/pwnagotchi.h"

namespace pip::net {
namespace {

portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
ListenTally s_tally;  // fed by the callback, under s_mux
ListenTally s_copy;   // the service task's copy (5 KB: static, not on its stack)
// The BSSID behind each notable row of the last snapshot, for a one-network
// capture. Addresses never leave pip_net, so they live only here.
uint8_t s_notable_bssid[Listening::kNotable][6];
int s_notable_count = 0;

// --- Pwnagotchi recognition (plan §4.2, Stage 2) ---------------------------
// The receive callback (Wi-Fi task) cheaply screens for a Pwnagotchi candidate
// (a broadcast beacon from de:ad:be:ef:de:ad) and copies the raw frame into a
// single-producer / single-consumer ring. The net service task decodes them
// off-callback (pwn::decode allocates and uses ~1.5 KB of stack) and records
// each distinct peer, sanitized to a hashed id and name, for main to fold into
// the shared encounter journal. Identities and addresses never leave pip_net.
constexpr size_t kPwnFrameMax = 1200;   // a stock advertisement is ~700 bytes
constexpr uint32_t kPwnRingSlots = 6;   // adverts are rare (one per peer per 300 ms)
constexpr int kPwnMaxPeers = 16;        // distinct Pwnagotchis tracked in a session

struct PwnSlot {
    uint16_t len;
    int8_t rssi;
    uint8_t frame[kPwnFrameMax];
};
PwnSlot *s_pwn_ring = nullptr;          // kPwnRingSlots slots, allocated while listening
std::atomic<uint32_t> s_pwn_head{0};    // written by the callback
std::atomic<uint32_t> s_pwn_tail{0};    // read by the service task

portMUX_TYPE s_pwn_mux = portMUX_INITIALIZER_UNLOCKED;  // guards the peers table
struct PwnPeer {
    uint64_t peer_id;
    char name[33];
    int8_t best_rssi;
    bool pending;  // a new sighting main hasn't drained yet
};
PwnPeer s_pwn_peers[kPwnMaxPeers];
int s_pwn_count = 0;

void pwn_listen_start()
{
    if (s_pwn_ring == nullptr) {
        s_pwn_ring = static_cast<PwnSlot *>(heap_caps_malloc(sizeof(PwnSlot) * kPwnRingSlots, MALLOC_CAP_INTERNAL));
    }
    s_pwn_head.store(0, std::memory_order_relaxed);
    s_pwn_tail.store(0, std::memory_order_relaxed);
    taskENTER_CRITICAL(&s_pwn_mux);
    s_pwn_count = 0;
    taskEXIT_CRITICAL(&s_pwn_mux);
}

void pwn_listen_stop()
{
    if (s_pwn_ring != nullptr) {
        heap_caps_free(s_pwn_ring);
        s_pwn_ring = nullptr;
    }
}

// Called from the receive callback. Copies a candidate frame into the ring if
// there is room; a dropped candidate is harmless (the peer beacons again).
void pwn_stash(const uint8_t *frame, size_t length, int rssi)
{
    if (s_pwn_ring == nullptr || length > kPwnFrameMax || !social::pwn::is_candidate(frame, length)) {
        return;
    }
    const uint32_t head = s_pwn_head.load(std::memory_order_relaxed);
    const uint32_t tail = s_pwn_tail.load(std::memory_order_acquire);
    if (head - tail >= kPwnRingSlots) {
        return;  // ring full
    }
    PwnSlot &slot = s_pwn_ring[head % kPwnRingSlots];
    slot.len = static_cast<uint16_t>(length);
    slot.rssi = static_cast<int8_t>(rssi);
    std::memcpy(slot.frame, frame, length);
    s_pwn_head.store(head + 1, std::memory_order_release);
}

// Records a decoded peer in the session table. Reports each distinct peer once
// (pending): a repeat keeps the best signal but doesn't re-report, so the
// journal counts one meeting per session, like a Pip look-around.
void pwn_record(uint64_t peer_id, const char *name, int8_t rssi)
{
    taskENTER_CRITICAL(&s_pwn_mux);
    for (int i = 0; i < s_pwn_count; ++i) {
        if (s_pwn_peers[i].peer_id == peer_id) {
            if (rssi > s_pwn_peers[i].best_rssi) {
                s_pwn_peers[i].best_rssi = rssi;
            }
            if (name[0] != '\0') {
                std::snprintf(s_pwn_peers[i].name, sizeof(s_pwn_peers[i].name), "%s", name);
            }
            taskEXIT_CRITICAL(&s_pwn_mux);
            return;
        }
    }
    if (s_pwn_count < kPwnMaxPeers) {
        PwnPeer &peer = s_pwn_peers[s_pwn_count++];
        peer.peer_id = peer_id;
        std::snprintf(peer.name, sizeof(peer.name), "%s", name);
        peer.best_rssi = rssi;
        peer.pending = true;
    }
    taskEXIT_CRITICAL(&s_pwn_mux);
}

void receive(void *buffer, wifi_promiscuous_pkt_type_t type)
{
    if (type != WIFI_PKT_MGMT && type != WIFI_PKT_DATA) {
        return;
    }
    const auto *packet = static_cast<const wifi_promiscuous_pkt_t *>(buffer);
    const wifi_pkt_rx_ctrl_t &rx = packet->rx_ctrl;
    if (rx.rx_state != 0 || rx.sig_len <= 4) {
        return;
    }
    const size_t length = rx.sig_len - 4;  // the FCS isn't kept
    // Ticks, not esp_timer: no 64-bit division per frame. Windows are seconds long.
    const uint32_t now_ms = static_cast<uint32_t>(xTaskGetTickCount()) * portTICK_PERIOD_MS;
    taskENTER_CRITICAL(&s_mux);
    s_tally.feed(packet->payload, length, rx.channel, rx.rssi, now_ms);
    taskEXIT_CRITICAL(&s_mux);
    // The capture (if any) runs outside the tally's lock: it has its own ring.
    capture_feed(packet->payload, length, rx.channel, rx.rssi, esp_timer_get_time());
    // Pwnagotchi candidates go to their own ring, decoded off the callback.
    pwn_stash(packet->payload, length, rx.rssi);
}

}  // namespace

// Decodes any stashed Pwnagotchi candidates (service task only; pwn::decode
// allocates and uses ~1.5 KB of stack, so never call it from the callback).
void pwn_drain()
{
    static social::pwn::Advert advert;  // ~250 bytes: off this task's stack
    uint32_t tail = s_pwn_tail.load(std::memory_order_relaxed);
    const uint32_t head = s_pwn_head.load(std::memory_order_acquire);
    while (tail != head) {
        const PwnSlot &slot = s_pwn_ring[tail % kPwnRingSlots];
        if (social::pwn::decode(slot.frame, slot.len, advert) == social::pwn::Result::Ok) {
            pwn_record(social::pwn::identity_id(advert.identity), advert.name, slot.rssi);
        }
        ++tail;
        s_pwn_tail.store(tail, std::memory_order_release);
    }
}

uint16_t pwn_seen()
{
    taskENTER_CRITICAL(&s_pwn_mux);
    const uint16_t count = static_cast<uint16_t>(s_pwn_count);
    taskEXIT_CRITICAL(&s_pwn_mux);
    return count;
}

size_t take_pwn_sightings(PwnSighting *out, size_t max)
{
    size_t n = 0;
    taskENTER_CRITICAL(&s_pwn_mux);
    for (int i = 0; i < s_pwn_count && n < max; ++i) {
        if (s_pwn_peers[i].pending) {
            out[n].peer_id = s_pwn_peers[i].peer_id;
            std::snprintf(out[n].name, sizeof(out[n].name), "%s", s_pwn_peers[i].name);
            out[n].rssi = s_pwn_peers[i].best_rssi;
            s_pwn_peers[i].pending = false;
            ++n;
        }
    }
    taskEXIT_CRITICAL(&s_pwn_mux);
    return n;
}

void listen_start(int channel)
{
    taskENTER_CRITICAL(&s_mux);
    s_tally.reset();
    taskEXIT_CRITICAL(&s_mux);
    pwn_listen_start();
    link_listen_mode();
    wifi_promiscuous_filter_t filter = {};
    filter.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA;
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_filter(&filter));
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous_rx_cb(receive));
    listen_tune(channel);
    ESP_ERROR_CHECK(esp_wifi_set_promiscuous(true));
}

bool listen_tune(int channel)
{
    return esp_wifi_set_channel(static_cast<uint8_t>(channel), WIFI_SECOND_CHAN_NONE) == ESP_OK;
}

void listen_dwell_done(int channel, uint32_t ms)
{
    taskENTER_CRITICAL(&s_mux);
    s_tally.dwell_done(channel, ms);
    taskEXIT_CRITICAL(&s_mux);
}

void listen_snapshot(Listening &out, uint32_t &events, uint32_t &overflow)
{
    taskENTER_CRITICAL(&s_mux);
    s_copy = s_tally;
    taskEXIT_CRITICAL(&s_mux);
    s_copy.fill(out);
    events = s_copy.events();
    overflow = s_copy.overflow();
    // Remember which network each notable row stands for, so a one-network
    // capture can be started by the row's index without the UI ever seeing an
    // address.
    s_notable_count = s_copy.notable_bssids(s_notable_bssid, Listening::kNotable);
}

size_t listen_networks(uint8_t out[][6], size_t max)
{
    taskENTER_CRITICAL(&s_mux);
    const int n = s_tally.beaconing_bssids(out, static_cast<int>(max));
    taskEXIT_CRITICAL(&s_mux);
    return static_cast<size_t>(n);
}

bool listen_capture_target(int index, uint8_t out[6])
{
    if (index < 0 || index >= s_notable_count) {
        return false;
    }
    std::memcpy(out, s_notable_bssid[index], 6);
    return true;
}

void listen_stop()
{
    esp_wifi_set_promiscuous(false);
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    pwn_listen_stop();
    link_stop();
}

}  // namespace pip::net
