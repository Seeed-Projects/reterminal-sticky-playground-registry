#include "pip/net/pcap.h"

#include <cstring>

namespace pip::net {
namespace {

// Little-endian stores, so the file is byte-identical on the device and the
// host test regardless of the build machine's endianness.
void put_u16(uint8_t *out, uint16_t value)
{
    out[0] = static_cast<uint8_t>(value);
    out[1] = static_cast<uint8_t>(value >> 8);
}

void put_u32(uint8_t *out, uint32_t value)
{
    out[0] = static_cast<uint8_t>(value);
    out[1] = static_cast<uint8_t>(value >> 8);
    out[2] = static_cast<uint8_t>(value >> 16);
    out[3] = static_cast<uint8_t>(value >> 24);
}

}  // namespace

void pcap_global_header(uint8_t out[kPcapGlobalHeaderBytes])
{
    std::memset(out, 0, kPcapGlobalHeaderBytes);
    put_u32(out + 0, 0xa1b2c3d4);  // microsecond timestamps, little-endian
    put_u16(out + 4, 2);           // version major
    put_u16(out + 6, 4);           // version minor
    // bytes 8..11 thiszone = 0, 12..15 sigfigs = 0 (already cleared)
    put_u32(out + 16, 65535);          // snaplen
    put_u32(out + 20, kPcapLinkType);  // LINKTYPE_IEEE802_11_RADIOTAP
}

void pcap_record_header(uint8_t out[kPcapRecordHeaderBytes], int64_t wall_us, uint32_t payload_bytes)
{
    int64_t seconds = wall_us / 1000000;
    int64_t micros = wall_us % 1000000;
    if (micros < 0) {  // keep the microseconds field in 0..999999 for negative times
        micros += 1000000;
        --seconds;
    }
    put_u32(out + 0, static_cast<uint32_t>(seconds));
    put_u32(out + 4, static_cast<uint32_t>(micros));
    put_u32(out + 8, payload_bytes);   // captured length
    put_u32(out + 12, payload_bytes);  // original length (we keep the whole frame)
}

uint16_t channel_frequency(uint8_t channel)
{
    if (channel == 14) {
        return 2484;
    }
    return static_cast<uint16_t>(2407 + 5 * channel);
}

void radiotap_header(uint8_t out[kRadiotapBytes], uint8_t channel, int8_t rssi)
{
    std::memset(out, 0, kRadiotapBytes);
    out[0] = 0;  // radiotap version
    out[1] = 0;  // pad
    put_u16(out + 2, kRadiotapBytes);
    // Present fields: flags (bit 1), channel (bit 3), dBm antenna signal (bit 5).
    put_u32(out + 4, (1u << 1) | (1u << 3) | (1u << 5));
    out[8] = 0;  // flags: the frame carries no FCS
    out[9] = 0;  // pad, so the channel field below is 2-byte aligned
    put_u16(out + 10, channel_frequency(channel));
    put_u16(out + 12, 0x0080);  // channel flags: 2.4 GHz
    out[14] = static_cast<uint8_t>(rssi);
    out[15] = 0;  // pad
}

bool capture_keep(const uint8_t *frame, size_t length, CaptureFilter filter, const uint8_t target[6])
{
    if (length < 10) {
        return false;  // shorter than any frame's addressing
    }
    if (filter == CaptureFilter::All) {
        return true;
    }
    if (filter == CaptureFilter::Management) {
        const unsigned type = (frame[0] >> 2) & 3;
        return type == 0;
    }
    // CaptureFilter::OneNetwork: match the target against addr1, and against
    // addr2/addr3 when the frame is long enough to carry them.
    if (std::memcmp(frame + 4, target, 6) == 0) {
        return true;
    }
    if (length >= 16 && std::memcmp(frame + 10, target, 6) == 0) {
        return true;
    }
    if (length >= 22 && std::memcmp(frame + 16, target, 6) == 0) {
        return true;
    }
    return false;
}

}  // namespace pip::net
