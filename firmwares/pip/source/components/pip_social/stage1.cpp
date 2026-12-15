#include "pip/social/stage1.h"

#include <cstdio>
#include <cstring>

namespace pip::social {
namespace {

void put_u16le(uint8_t *p, uint16_t v)
{
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
}

uint16_t get_u16le(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] | (p[1] << 8));
}

// Find an AD structure of the given type in an advertising payload. Returns a
// pointer to its value and sets value_len, or nullptr. Tolerant of a final
// truncated structure (stops rather than reading past the end).
const uint8_t *find_ad(const uint8_t *adv, size_t length, uint8_t ad_type, size_t &value_len)
{
    for (size_t i = 0; i + 1 < length;) {
        const uint8_t field_len = adv[i];
        if (field_len == 0 || i + 1 + field_len > length) {
            break;
        }
        const uint8_t type = adv[i + 1];
        if (type == ad_type) {
            value_len = field_len - 1;
            return adv + i + 2;
        }
        i += 1 + field_len;
    }
    value_len = 0;
    return nullptr;
}

}  // namespace

size_t build_profile(const Profile &profile, uint8_t out[kProfileBytes])
{
    out[0] = kMagic0;
    out[1] = kMagic1;
    out[2] = profile.version;
    for (int i = 0; i < 8; ++i) {
        out[3 + i] = static_cast<uint8_t>((profile.pip_id >> (8 * i)) & 0xFF);
    }
    put_u16le(out + 11, profile.appearance_seed);
    out[13] = profile.mood;
    out[14] = profile.flags;
    return kProfileBytes;
}

bool parse_profile(const uint8_t *data, size_t length, Profile &out)
{
    if (data == nullptr || length < kProfileBytes || data[0] != kMagic0 || data[1] != kMagic1) {
        return false;
    }
    out.version = data[2];
    out.pip_id = 0;
    for (int i = 0; i < 8; ++i) {
        out.pip_id |= static_cast<uint64_t>(data[3 + i]) << (8 * i);
    }
    out.appearance_seed = get_u16le(data + 11);
    out.mood = data[13];
    out.flags = data[14];
    return true;
}

size_t build_service_data(const Profile &profile, uint8_t out[kAdvertPayloadBytes])
{
    out[0] = profile.version;
    for (int i = 0; i < 8; ++i) {
        out[1 + i] = static_cast<uint8_t>((profile.pip_id >> (8 * i)) & 0xFF);
    }
    out[9] = profile.flags;
    return kAdvertPayloadBytes;
}

bool parse_service_data(const uint8_t *data, size_t length, Profile &out)
{
    if (data == nullptr || length < kAdvertPayloadBytes || data[0] < 2) {
        return false;
    }
    out = Profile{};
    out.version = data[0];
    out.pip_id = 0;
    for (int i = 0; i < 8; ++i) {
        out.pip_id |= static_cast<uint64_t>(data[1 + i]) << (8 * i);
    }
    out.flags = data[9];
    return true;
}

size_t build_adv_data(const Profile &profile, uint8_t out[31])
{
    size_t used = 0;
    // Flags: LE general discoverable, BR/EDR not supported.
    out[used++] = 0x02;
    out[used++] = 0x01;
    out[used++] = 0x06;
    // Service data, 128-bit UUID: length, type 0x21, the UUID, the payload.
    out[used++] = static_cast<uint8_t>(1 + sizeof(kServiceUuid) + kAdvertPayloadBytes);
    out[used++] = 0x21;
    std::memcpy(out + used, kServiceUuid, sizeof(kServiceUuid));
    used += sizeof(kServiceUuid);
    build_service_data(profile, out + used);
    used += kAdvertPayloadBytes;
    return used;  // 31
}

size_t build_scan_response(const char *name, uint8_t out[31])
{
    size_t used = 0;
    size_t name_len = name != nullptr ? std::strlen(name) : 0;
    // Keep room for the 128-bit UUID structure (2 + 16 bytes) after the name.
    if (name_len > 31 - 2 - 18) {
        name_len = 31 - 2 - 18;
    }
    out[used++] = static_cast<uint8_t>(1 + name_len);
    out[used++] = 0x09;  // complete local name
    std::memcpy(out + used, name, name_len);
    used += name_len;
    out[used++] = 0x11;  // length 17
    out[used++] = 0x07;  // complete list of 128-bit service UUIDs
    std::memcpy(out + used, kServiceUuid, sizeof(kServiceUuid));
    used += sizeof(kServiceUuid);
    return used;
}

bool parse_advert(const uint8_t *adv, size_t length, Profile &out)
{
    size_t value_len = 0;
    const uint8_t *data = find_ad(adv, length, 0x21, value_len);
    if (data == nullptr || value_len < sizeof(kServiceUuid) ||
        std::memcmp(data, kServiceUuid, sizeof(kServiceUuid)) != 0) {
        return false;
    }
    return parse_service_data(data + sizeof(kServiceUuid), value_len - sizeof(kServiceUuid), out);
}

size_t advert_name(const uint8_t *adv, size_t length, char *name_out, size_t name_cap)
{
    if (name_cap == 0) {
        return 0;
    }
    name_out[0] = '\0';
    size_t value_len = 0;
    const uint8_t *name = find_ad(adv, length, 0x09, value_len);  // complete name
    if (name == nullptr) {
        name = find_ad(adv, length, 0x08, value_len);  // shortened name
    }
    if (name == nullptr || value_len == 0) {
        return 0;
    }
    size_t n = value_len < name_cap - 1 ? value_len : name_cap - 1;
    std::memcpy(name_out, name, n);
    name_out[n] = '\0';
    return n;
}

void short_label(uint64_t pip_id, char *out, size_t cap)
{
    // The top 16 bits of the id, which are random, as four hex digits.
    std::snprintf(out, cap, "Pip-%04X", static_cast<unsigned>((pip_id >> 48) & 0xFFFF));
}

}  // namespace pip::social
