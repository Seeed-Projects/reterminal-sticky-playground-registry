#include "pip/social/pwnagotchi.h"

#include <cmath>
#include <cstring>
#include <memory>

#include "cJSON.h"

namespace pip::social::pwn {
namespace {

constexpr uint8_t kBroadcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
constexpr uint8_t kBeacon = 0x80;      // frame control: management, subtype 8
constexpr size_t kHeaderBytes = 24;    // frame control, duration, 3 addresses, sequence
constexpr size_t kElementsAt = 36;     // after timestamp, interval and capability
constexpr uint16_t kInterval = 100;    // pwngrid's values
constexpr uint16_t kCapability = 1041;
constexpr uint8_t kPayloadId = 222;
constexpr uint8_t kCompressionId = 223;
constexpr uint8_t kStreamId = 226;
constexpr size_t kChunkBytes = 255;

using JsonPtr = std::unique_ptr<cJSON, decltype(&cJSON_Delete)>;

// Copies a JSON string, cut at a UTF-8 character boundary.
void copy_text(const cJSON *object, const char *key, char *out, size_t size)
{
    out[0] = '\0';
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsString(item) || item->valuestring == nullptr) {
        return;
    }
    const char *text = item->valuestring;
    size_t length = std::strlen(text);
    if (length >= size) {
        length = size - 1;
        // Back up until the first byte left out starts a character.
        while (length > 0 && (static_cast<uint8_t>(text[length]) & 0xC0) == 0x80) {
            --length;
        }
    }
    for (size_t i = 0; i < length; ++i) {
        const auto byte = static_cast<uint8_t>(text[i]);
        out[i] = (byte < 0x20 || byte == 0x7F) ? '?' : text[i];
    }
    out[length] = '\0';
}

int64_t read_count(const cJSON *object, const char *key)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    // 2^53: every whole number up to here is exact in a double.
    if (!cJSON_IsNumber(item) || item->valuedouble < 0 || item->valuedouble > 9007199254740992.0 ||
        item->valuedouble != std::floor(item->valuedouble)) {
        return -1;
    }
    return static_cast<int64_t>(item->valuedouble);
}

bool read_identity(const cJSON *object, char *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, "identity");
    if (!cJSON_IsString(item) || item->valuestring == nullptr || std::strlen(item->valuestring) != 64) {
        return false;
    }
    for (int i = 0; i < 64; ++i) {
        char c = item->valuestring[i];
        if (c >= 'A' && c <= 'F') {
            c = static_cast<char>(c - 'A' + 'a');
        } else if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
            return false;
        }
        out[i] = c;
    }
    out[64] = '\0';
    return true;
}

}  // namespace

const char *result_name(Result result)
{
    switch (result) {
    case Result::Ok:
        return "ok";
    case Result::NotAdvert:
        return "not an advertisement";
    case Result::Malformed:
        return "malformed";
    case Result::NoPayload:
        return "no payload";
    case Result::Compressed:
        return "compressed";
    case Result::Stream:
        return "stream";
    case Result::TooLarge:
        return "too large";
    case Result::BadJson:
        return "bad JSON";
    case Result::NoIdentity:
        return "no identity";
    }
    return "?";
}

bool is_candidate(const uint8_t *frame, size_t length)
{
    return length >= kHeaderBytes && frame[0] == kBeacon && std::memcmp(frame + 4, kBroadcast, 6) == 0 &&
           std::memcmp(frame + 10, kSignatureAddr, 6) == 0;
}

Result decode(const uint8_t *frame, size_t length, Advert &out)
{
    out = Advert{};
    if (!is_candidate(frame, length)) {
        return Result::NotAdvert;
    }
    if (length < kElementsAt) {
        return Result::Malformed;
    }
    std::memcpy(out.session_id, frame + 16, 6);

    uint8_t payload[kMaxPayload];
    size_t payload_bytes = 0;
    bool compressed = false;
    bool stream = false;
    bool too_large = false;
    size_t at = kElementsAt;
    while (at < length) {
        if (length - at < 2 || frame[at + 1] > length - at - 2) {
            return Result::Malformed;
        }
        const uint8_t id = frame[at];
        const uint8_t size = frame[at + 1];
        const uint8_t *data = frame + at + 2;
        if (id == kPayloadId) {
            ++out.chunks;
            if (payload_bytes + size > kMaxPayload) {
                too_large = true;
            } else {
                std::memcpy(payload + payload_bytes, data, size);
                payload_bytes += size;
            }
        } else if (id == kCompressionId) {
            compressed = true;
        } else if (id == kStreamId) {
            stream = true;
        }
        at += 2 + size;
    }
    if (stream) {
        return Result::Stream;
    }
    if (compressed) {
        return Result::Compressed;
    }
    if (too_large) {
        return Result::TooLarge;
    }
    if (out.chunks == 0) {
        return Result::NoPayload;
    }
    out.payload_bytes = payload_bytes;

    JsonPtr root(cJSON_ParseWithLength(reinterpret_cast<const char *>(payload), payload_bytes), cJSON_Delete);
    if (!cJSON_IsObject(root.get())) {
        return Result::BadJson;
    }
    if (!read_identity(root.get(), out.identity)) {
        return Result::NoIdentity;
    }
    copy_text(root.get(), "name", out.name, sizeof(out.name));
    copy_text(root.get(), "face", out.face, sizeof(out.face));
    copy_text(root.get(), "version", out.version, sizeof(out.version));
    copy_text(root.get(), "grid_version", out.grid_version, sizeof(out.grid_version));
    out.pwnd_run = read_count(root.get(), "pwnd_run");
    out.pwnd_tot = read_count(root.get(), "pwnd_tot");
    out.uptime_s = read_count(root.get(), "uptime");
    out.epoch = read_count(root.get(), "epoch");
    out.timestamp = read_count(root.get(), "timestamp");
    return Result::Ok;
}

uint64_t identity_id(const char identity[65])
{
    uint64_t hash = 1469598103934665603ull;  // FNV-1a offset basis
    for (int i = 0; i < 64 && identity[i] != '\0'; ++i) {
        hash ^= static_cast<uint8_t>(identity[i]);
        hash *= 1099511628211ull;  // FNV-1a prime
    }
    return hash;
}

size_t build(const uint8_t session_id[6], const char *json, size_t json_length, uint8_t *out, size_t capacity)
{
    if (json_length == 0 || json_length > kMaxPayload) {
        return 0;
    }
    const size_t chunks = (json_length + kChunkBytes - 1) / kChunkBytes;
    const size_t total = kElementsAt + 2 * chunks + json_length;
    if (total > capacity) {
        return 0;
    }
    std::memset(out, 0, kElementsAt);
    out[0] = kBeacon;
    std::memcpy(out + 4, kBroadcast, 6);
    std::memcpy(out + 10, kSignatureAddr, 6);
    std::memcpy(out + 16, session_id, 6);
    // Timestamp and sequence number stay 0, as pwngrid leaves them.
    out[32] = kInterval & 0xFF;
    out[33] = kInterval >> 8;
    out[34] = kCapability & 0xFF;
    out[35] = kCapability >> 8;
    size_t at = kElementsAt;
    for (size_t done = 0; done < json_length; done += kChunkBytes) {
        const size_t size = json_length - done < kChunkBytes ? json_length - done : kChunkBytes;
        out[at] = kPayloadId;
        out[at + 1] = static_cast<uint8_t>(size);
        std::memcpy(out + at + 2, json + done, size);
        at += 2 + size;
    }
    return total;
}

}  // namespace pip::social::pwn
