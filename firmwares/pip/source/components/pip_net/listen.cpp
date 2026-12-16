// The listening tally (pip/net/listen.h). Host-buildable, like survey.cpp;
// host/CMakeLists.txt builds it too. It runs inside the radio's receive
// callback on the device, so it never allocates or logs.
#include "pip/net/listen.h"

#include <algorithm>
#include <cstring>

namespace pip::net {
namespace {

constexpr uint8_t kEapolSnap[8] = {0xAA, 0xAA, 0x03, 0x00, 0x00, 0x00, 0x88, 0x8E};

bool group_address(const uint8_t *address)
{
    return (address[0] & 1) != 0;
}

int bits(uint8_t value)
{
    int n = 0;
    for (; value != 0; value &= static_cast<uint8_t>(value - 1)) {
        ++n;
    }
    return n;
}

}  // namespace

int handshake_message(const uint8_t *body, size_t length)
{
    // EAPOL header: version, type (3 = key), body length; then the key
    // descriptor's type and its key information, big-endian.
    if (body == nullptr || length < 7 || body[1] != 3) {
        return 0;
    }
    const unsigned info = (static_cast<unsigned>(body[5]) << 8) | body[6];
    constexpr unsigned kPairwise = 0x0008;
    constexpr unsigned kAck = 0x0080;
    constexpr unsigned kMic = 0x0100;
    constexpr unsigned kSecure = 0x0200;
    if ((info & kPairwise) == 0) {
        return 0;  // a group key handshake
    }
    const bool ack = (info & kAck) != 0;
    const bool mic = (info & kMic) != 0;
    if (ack) {
        return mic ? 3 : 1;
    }
    if (!mic) {
        return 0;
    }
    if (info & kSecure) {
        return 4;
    }
    // WPA (not RSN) leaves Secure clear in message 4, whose nonce is zero;
    // message 2 carries the station's nonce. The nonce starts after the
    // descriptor type, key information, key length and replay counter.
    constexpr size_t kNonce = 4 + 1 + 2 + 2 + 8;
    if (length < kNonce + 32) {
        return 2;
    }
    for (size_t i = 0; i < 32; ++i) {
        if (body[kNonce + i] != 0) {
            return 2;
        }
    }
    return 4;
}

void ListenTally::reset()
{
    // Field by field: a whole new tally would be a 5 KB temporary on the stack.
    count_ = 0;
    overflow_ = forgotten_ = frames_ = deauth_ = disassoc_ = eapol_ = events_ = 0;
    handshakes_ = bursts_ = 0;
    for (int c = 0; c < kChannelSlots; ++c) {
        dwell_frames_[c] = rate_x16_[c] = 0;
        rated_[c] = false;
    }
}

ListenTally::Entry *ListenTally::find(const uint8_t bssid[6])
{
    for (int i = 0; i < count_; ++i) {
        if (std::memcmp(entries_[i].bssid, bssid, 6) == 0) {
            return &entries_[i];
        }
    }
    return nullptr;
}

ListenTally::Entry *ListenTally::claim(const uint8_t bssid[6], int channel, int rssi, uint32_t now_ms)
{
    if (group_address(bssid)) {
        return nullptr;  // not a network's address
    }
    Entry *entry = find(bssid);
    if (entry == nullptr) {
        if (count_ < kMaxNetworks) {
            entry = &entries_[count_++];
        } else {
            for (Entry &each : entries_) {
                const bool quiet = each.deauth == 0 && each.disassoc == 0 && each.eapol == 0;
                if (quiet && (entry == nullptr || static_cast<int32_t>(each.last_ms - entry->last_ms) < 0)) {
                    entry = &each;
                }
            }
            if (entry == nullptr) {
                ++overflow_;
                return nullptr;
            }
            if (entry->beaconing) {
                ++forgotten_;
            }
        }
        *entry = Entry();
        std::memcpy(entry->bssid, bssid, 6);
        entry->channel = static_cast<uint8_t>(channel > 0 && channel < kChannelSlots ? channel : 0);
        entry->rssi = static_cast<int8_t>(std::clamp(rssi, -128, 127));
    }
    entry->rssi = static_cast<int8_t>(std::max<int>(entry->rssi, std::clamp(rssi, -128, 127)));
    entry->last_ms = now_ms;
    return entry;
}

void ListenTally::feed(const uint8_t *frame, size_t length, int channel, int rssi, uint32_t now_ms)
{
    if (frame == nullptr || length < 10 || (frame[0] & 3) != 0) {
        return;  // shorter than any header, or not protocol version 0
    }
    ++frames_;
    if (channel > 0 && channel < kChannelSlots) {
        ++dwell_frames_[channel];
    }
    const unsigned type = (frame[0] >> 2) & 3;
    const unsigned subtype = frame[0] >> 4;
    if (type == 0 && length >= 24) {
        if (subtype == 8 || subtype == 5) {  // beacon, probe response
            note_beacon(frame, length, channel, rssi, now_ms);
        } else if (subtype == 0xC || subtype == 0xA) {
            note_leave(frame, subtype == 0xC, channel, rssi, now_ms);
        }
    } else if (type == 2) {
        note_data(frame, length, channel, rssi, now_ms);
    }
}

void ListenTally::note_beacon(const uint8_t *frame, size_t length, int channel, int rssi, uint32_t now_ms)
{
    constexpr size_t kElements = 24 + 12;  // header, then timestamp, interval and capabilities
    if (length < kElements) {
        return;
    }
    const uint8_t *ssid = nullptr;
    size_t ssid_length = 0;
    int ds_channel = 0;
    for (size_t i = kElements; i + 2 <= length;) {
        const uint8_t id = frame[i];
        const uint8_t size = frame[i + 1];
        if (i + 2 + size > length) {
            break;
        }
        if (id == 0 && ssid == nullptr && size <= 32) {
            ssid = frame + i + 2;
            ssid_length = size;
        } else if (id == 3 && size == 1) {
            ds_channel = frame[i + 2];
        }
        i += 2 + static_cast<size_t>(size);
    }
    const int home = ds_channel > 0 && ds_channel < kChannelSlots ? ds_channel : channel;
    Entry *entry = claim(frame + 16, home, rssi, now_ms);
    if (entry == nullptr) {
        return;
    }
    entry->beaconing = true;
    if (ds_channel > 0 && ds_channel < kChannelSlots) {
        entry->channel = static_cast<uint8_t>(ds_channel);
    }
    bool named = false;
    for (size_t i = 0; i < ssid_length; ++i) {
        named = named || ssid[i] != 0;
    }
    if (named) {  // hidden networks send an empty or zeroed name; keep one learned from a probe response
        for (size_t i = 0; i < ssid_length; ++i) {
            const uint8_t c = ssid[i];
            entry->ssid[i] = static_cast<char>(c < 0x20 || c == 0x7F ? '?' : c);
        }
        entry->ssid[ssid_length] = '\0';
    }
}

void ListenTally::note_leave(const uint8_t *frame, bool deauth, int channel, int rssi, uint32_t now_ms)
{
    // Counted whether or not the frame is protected (802.11w): its type shows either way.
    ++(deauth ? deauth_ : disassoc_);
    Entry *entry = claim(frame + 16, channel, rssi, now_ms);
    if (entry == nullptr) {
        return;
    }
    if (entry->deauth == 0 && entry->disassoc == 0) {
        ++events_;  // the first on this network
    }
    uint16_t &count = deauth ? entry->deauth : entry->disassoc;
    count = static_cast<uint16_t>(std::min(count + 1, 0xFFFF));
    if (entry->window_count == 0 || now_ms - entry->window_ms > kBurstWindowMs) {
        entry->window_ms = now_ms;
        entry->window_count = 0;
        entry->window_counted = false;
    }
    entry->window_count = static_cast<uint16_t>(std::min(entry->window_count + 1, 0xFFFF));
    entry->most = std::max(entry->most, entry->window_count);
    if (!entry->window_counted && entry->window_count >= kBurstFrames) {
        entry->window_counted = true;
        ++bursts_;
        ++events_;
    }
}

void ListenTally::note_data(const uint8_t *frame, size_t length, int channel, int rssi, uint32_t now_ms)
{
    const unsigned subtype = frame[0] >> 4;
    const uint8_t flags = frame[1];
    if ((subtype & 0x4) != 0 || (flags & 0x40) != 0) {
        return;  // no body (null, CF), or protected: EAPOL frames that matter travel in the clear
    }
    const unsigned ds = flags & 0x03;
    size_t header = 24;
    if (ds == 0x03) {
        header += 6;  // fourth address
    }
    if (subtype & 0x8) {
        header += 2;  // QoS control
        if (flags & 0x80) {
            header += 4;  // HT control
        }
    }
    if (length < header + sizeof(kEapolSnap) || std::memcmp(frame + header, kEapolSnap, sizeof(kEapolSnap)) != 0) {
        return;
    }
    ++eapol_;
    // The network's address: addr3 between stations, addr1 to the access
    // point, addr2 from it. Frames between access points name none.
    const uint8_t *bssid = ds == 0 ? frame + 16 : ds == 1 ? frame + 4 : ds == 2 ? frame + 10 : nullptr;
    Entry *entry = bssid != nullptr ? claim(bssid, channel, rssi, now_ms) : nullptr;
    if (entry == nullptr) {
        return;
    }
    entry->eapol = static_cast<uint16_t>(std::min(entry->eapol + 1, 0xFFFF));
    const int message = handshake_message(frame + header + sizeof(kEapolSnap), length - header - sizeof(kEapolSnap));
    if (message == 0) {
        return;
    }
    if (entry->messages == 0 || now_ms - entry->handshake_ms > kHandshakeWindowMs) {
        entry->handshake_ms = now_ms;
        entry->messages = 0;
        entry->handshake_counted = false;
    }
    entry->messages = static_cast<uint8_t>(entry->messages | (1u << (message - 1)));
    if (!entry->handshake_counted && bits(entry->messages) >= 2) {
        entry->handshake_counted = true;
        entry->handshakes = static_cast<uint16_t>(std::min(entry->handshakes + 1, 0xFFFF));
        ++handshakes_;
        ++events_;
    }
}

void ListenTally::dwell_done(int channel, uint32_t ms)
{
    if (channel <= 0 || channel >= kChannelSlots || ms == 0) {
        return;
    }
    // Times 16 for a fraction; 32-bit only (64-bit division is a library call on the S3).
    const uint32_t frames = std::min<uint32_t>(dwell_frames_[channel], 200000);
    const uint32_t rate = frames * 16000u / ms;
    rate_x16_[channel] = rated_[channel] ? (rate_x16_[channel] * 5 + rate * 3) / 8 : rate;
    rated_[channel] = true;
    dwell_frames_[channel] = 0;
}

uint16_t ListenTally::networks() const
{
    uint32_t n = forgotten_;
    for (int i = 0; i < count_; ++i) {
        n += entries_[i].beaconing ? 1 : 0;
    }
    return static_cast<uint16_t>(std::min<uint32_t>(n, 0xFFFF));
}

int ListenTally::select_notable(const Entry *out[kMaxNetworks]) const
{
    int n = 0;
    for (int i = 0; i < count_; ++i) {
        const Entry &e = entries_[i];
        if (e.deauth != 0 || e.disassoc != 0 || e.eapol != 0) {
            out[n++] = &e;
        }
    }
    // Bursts first, then handshakes, then the most frames.
    const auto before = [](const Entry *a, const Entry *b) {
        const bool a_burst = a->most >= kBurstFrames;
        const bool b_burst = b->most >= kBurstFrames;
        if (a_burst != b_burst) {
            return a_burst;
        }
        if (a_burst && a->most != b->most) {
            return a->most > b->most;
        }
        if (a->handshakes != b->handshakes) {
            return a->handshakes > b->handshakes;
        }
        const int a_frames = a->deauth + a->disassoc + a->eapol;
        const int b_frames = b->deauth + b->disassoc + b->eapol;
        return a_frames != b_frames ? a_frames > b_frames : a < b;  // then the order heard
    };
    std::sort(out, out + n, before);
    return n;
}

int ListenTally::notable_bssids(uint8_t out[][6], int max) const
{
    const Entry *notable[kMaxNetworks];
    const int n = select_notable(notable);
    const int give = std::min(n, max);
    for (int i = 0; i < give; ++i) {
        std::memcpy(out[i], notable[i]->bssid, 6);
    }
    return give;
}

int ListenTally::beaconing_bssids(uint8_t out[][6], int max) const
{
    int n = 0;
    for (int i = 0; i < count_ && n < max; ++i) {
        if (entries_[i].beaconing) {
            std::memcpy(out[n], entries_[i].bssid, 6);
            ++n;
        }
    }
    return n;
}

void ListenTally::fill(Listening &out) const
{
    out.frames = frames_;
    out.networks = networks();
    out.deauth = deauth_;
    out.disassoc = disassoc_;
    out.eapol = eapol_;
    out.handshakes = handshakes_;
    out.bursts = bursts_;
    for (int c = 0; c < kChannelSlots; ++c) {
        out.rate[c] = static_cast<uint16_t>(std::min<uint32_t>((rate_x16_[c] + 8) / 16, 0xFFFF));
        out.networks_on[c] = 0;
    }
    for (int i = 0; i < count_; ++i) {
        const Entry &e = entries_[i];
        if (e.beaconing && e.channel > 0 && e.channel < kChannelSlots) {
            ++out.networks_on[e.channel];
        }
    }
    const Entry *notable[kMaxNetworks];
    const int n = select_notable(notable);
    out.notable_count = std::min(n, Listening::kNotable);
    for (int i = 0; i < out.notable_count; ++i) {
        const Entry &e = *notable[i];
        NotableNetwork &to = out.notable[i];
        to = NotableNetwork();
        std::memcpy(to.ssid, e.ssid, sizeof(to.ssid));
        to.channel = e.channel;
        to.rssi = e.rssi;
        to.deauth = e.deauth;
        to.disassoc = e.disassoc;
        to.most = e.most;
        to.eapol = e.eapol;
        to.handshakes = e.handshakes;
    }
    for (int i = out.notable_count; i < Listening::kNotable; ++i) {
        out.notable[i] = NotableNetwork();
    }
}

}  // namespace pip::net
