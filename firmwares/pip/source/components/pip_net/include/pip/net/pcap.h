#pragma once

#include <cstddef>
#include <cstdint>

// The byte layout for saving captured frames to a .pcap file (plan §4.3's
// "Capture"), split out so the host tests can check it against what Wireshark
// and tshark expect. Pure data with no ESP-IDF dependency: the device writer
// (capture.cpp) and the host tests both use it as is.
//
// A capture is read-only: Pip writes down frames already in the air, with a
// radiotap header carrying the channel and signal, in the standard PCAP
// container. Nothing is ever transmitted. Files hold other devices' traffic,
// so they stay on the card and on the phone page behind the PIN; the serial
// log and backups never carry their contents, names or addresses.
namespace pip::net {

// LINKTYPE_IEEE802_11_RADIOTAP: every record is a radiotap header then the
// 802.11 frame (without its FCS, which the radio strips).
inline constexpr uint32_t kPcapLinkType = 127;
inline constexpr size_t kPcapGlobalHeaderBytes = 24;
inline constexpr size_t kPcapRecordHeaderBytes = 16;
inline constexpr size_t kRadiotapBytes = 16;

// Which frames a capture keeps.
enum class CaptureFilter : uint8_t {
    All = 0,         // every management and data frame the Listen view hears
    Management = 1,  // management frames only (beacons, probes, auth, the leave frames)
    OneNetwork = 2,  // only frames addressed to, from or for one BSSID
};

// Fills the 24-byte PCAP global header (microsecond timestamps, snap length
// 65535, radiotap link type). Little-endian, as the magic a1b2c3d4 says.
void pcap_global_header(uint8_t out[kPcapGlobalHeaderBytes]);

// Fills the 16-byte PCAP record header before one frame's bytes. `wall_us` is
// the capture time in microseconds since the Unix epoch (or since boot when
// Pip has no clock); `payload_bytes` is the radiotap header plus the frame.
void pcap_record_header(uint8_t out[kPcapRecordHeaderBytes], int64_t wall_us, uint32_t payload_bytes);

// Fills the 16-byte radiotap header: flags (the frame carries no FCS), the
// 2.4 GHz channel frequency, and the signal in dBm.
void radiotap_header(uint8_t out[kRadiotapBytes], uint8_t channel, int8_t rssi);

// The 2.4 GHz centre frequency in MHz for a channel (1 to 14).
uint16_t channel_frequency(uint8_t channel);

// Whether a frame passes the filter. `frame` is the 802.11 frame from its
// header onward (no FCS); `target` is the BSSID for CaptureFilter::OneNetwork,
// matched against the frame's three addresses. A frame too short to read is
// dropped.
bool capture_keep(const uint8_t *frame, size_t length, CaptureFilter filter, const uint8_t target[6]);

}  // namespace pip::net
