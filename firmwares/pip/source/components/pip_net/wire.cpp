#include "pip/net/wire.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include "cJSON.h"
#include "pip/state/zone.h"

namespace pip::net {
namespace {

constexpr size_t kHeader = 12;
constexpr uint16_t kTypeA = 1;
constexpr uint16_t kClassIn = 1;
constexpr uint32_t kTtlS = 10;  // short: phones keep using the hotspot's answers only briefly

uint16_t get16(const uint8_t *p)
{
    return static_cast<uint16_t>(p[0] << 8 | p[1]);
}

void put16(uint8_t *p, uint16_t value)
{
    p[0] = static_cast<uint8_t>(value >> 8);
    p[1] = static_cast<uint8_t>(value);
}

int hex_digit(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

}  // namespace

size_t dns_reply(const uint8_t *query, size_t length, const uint8_t ip[4], uint8_t *out, size_t capacity)
{
    if (length < kHeader) {
        return 0;
    }
    const uint16_t flags = get16(query + 2);
    const bool is_response = (flags & 0x8000) != 0;
    const int opcode = (flags >> 11) & 0xF;
    // One question, no answers or authority records. Additional records (an
    // EDNS OPT record, usually) are allowed and dropped from the reply.
    if (is_response || opcode != 0 || get16(query + 4) != 1 || get16(query + 6) != 0 || get16(query + 8) != 0) {
        return 0;
    }

    // The question's name: plain labels only (a question can't be compressed).
    size_t at = kHeader;
    size_t name_length = 0;
    while (true) {
        if (at >= length) {
            return 0;
        }
        const uint8_t label = query[at];
        if (label == 0) {
            ++at;
            break;
        }
        if (label > 63) {
            return 0;
        }
        name_length += label + 1;
        if (name_length > 255) {
            return 0;
        }
        at += 1 + label;
    }
    if (at + 4 > length) {
        return 0;
    }
    const uint16_t type = get16(query + at);
    const uint16_t klass = get16(query + at + 2);
    const size_t question_end = at + 4;

    const bool answer = type == kTypeA && klass == kClassIn;
    const size_t reply_length = question_end + (answer ? 16 : 0);
    if (reply_length > capacity) {
        return 0;
    }
    std::memcpy(out, query, question_end);
    put16(out + 2, static_cast<uint16_t>(0x8000 | 0x0400 | (flags & 0x0100)));  // response, authoritative, RD echoed
    put16(out + 4, 1);
    put16(out + 6, answer ? 1 : 0);
    put16(out + 8, 0);
    put16(out + 10, 0);
    if (answer) {
        uint8_t *record = out + question_end;
        put16(record, 0xC000 | kHeader);  // the name: a pointer to the question's
        put16(record + 2, kTypeA);
        put16(record + 4, kClassIn);
        put16(record + 6, static_cast<uint16_t>(kTtlS >> 16));
        put16(record + 8, static_cast<uint16_t>(kTtlS));
        put16(record + 10, 4);
        std::memcpy(record + 12, ip, 4);
    }
    return reply_length;
}

bool form_value(const char *body, const char *name, char *out, size_t size)
{
    const size_t name_length = std::strlen(name);
    out[0] = '\0';
    for (const char *p = body; *p != '\0';) {
        const char *end = std::strchr(p, '&');
        if (end == nullptr) {
            end = p + std::strlen(p);
        }
        if (static_cast<size_t>(end - p) > name_length && std::strncmp(p, name, name_length) == 0 &&
            p[name_length] == '=') {
            size_t used = 0;
            for (const char *q = p + name_length + 1; q < end; ++q) {
                char c = *q;
                if (c == '+') {
                    c = ' ';
                } else if (c == '%' && q + 2 < end && hex_digit(q[1]) >= 0 && hex_digit(q[2]) >= 0) {
                    c = static_cast<char>(hex_digit(q[1]) * 16 + hex_digit(q[2]));
                    q += 2;
                }
                if (c == '\0' || used + 1 >= size) {
                    wipe(out, size);
                    return false;
                }
                out[used++] = c;
            }
            out[used] = '\0';
            return true;
        }
        p = *end != '\0' ? end + 1 : end;
    }
    return false;
}

const char *check_wifi(const char *ssid, const char *password)
{
    const size_t ssid_length = std::strlen(ssid);
    const size_t password_length = std::strlen(password);
    if (ssid_length == 0) {
        return "Enter your Wi-Fi network's name.";
    }
    if (ssid_length > 32) {
        return "A Wi-Fi network's name has at most 32 bytes.";
    }
    if (password_length != 0 && (password_length < 8 || password_length > 63)) {
        return "A Wi-Fi password has 8 to 63 characters.";
    }
    return nullptr;
}

const char *check_key(const char *key, bool openai)
{
    const size_t length = std::strlen(key);
    if (length == 0) {
        return nullptr;
    }
    bool ok = openai ? length >= 20 && std::strncmp(key, "sk-", 3) == 0 : length >= 8;
    for (size_t i = 0; ok && i < length; ++i) {
        const char c = key[i];
        ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    }
    if (ok) {
        return nullptr;
    }
    return openai ? "That doesn't look like an OpenAI API key (they start with sk-)."
                  : "That doesn't look like a bridge token (letters and digits, like abcd-efgh-jkmn-pqrs).";
}

void tidy_key(char *key)
{
    char *out = key;
    for (const char *in = key; *in != '\0'; ++in) {
        if (*in != ' ' && *in != '\t' && *in != '\r' && *in != '\n') {
            *out++ = *in;
        }
    }
    *out = '\0';
}

const char *check_service(const char *address, char *base, size_t size)
{
    base[0] = '\0';
    std::string text = address;
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.pop_back();
    }
    size_t start = 0;
    while (start < text.size() && std::isspace(static_cast<unsigned char>(text[start]))) {
        ++start;
    }
    text.erase(0, start);
    if (text.empty()) {
        return nullptr;
    }
    std::string scheme = "http://";
    const size_t colon_slashes = text.find("://");
    if (colon_slashes != std::string::npos) {
        scheme = text.substr(0, colon_slashes + 3);
        for (char &c : scheme) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        if (scheme != "http://" && scheme != "https://") {
            return "The address starts with http:// (or https://).";
        }
        text.erase(0, colon_slashes + 3);
    }
    for (const char *ending : {"/v1/", "/v1", "/"}) {
        const size_t length = std::strlen(ending);
        if (text.size() > length && text.compare(text.size() - length, length, ending) == 0) {
            text.resize(text.size() - length);
            break;
        }
    }
    const size_t port_at = text.find(':');
    const std::string host = text.substr(0, port_at);
    bool ok = !host.empty() && host.size() <= 63 && host.front() != '.' && host.front() != '-';
    for (char c : host) {
        ok = ok && (std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-');
    }
    if (ok && port_at != std::string::npos) {
        const std::string port = text.substr(port_at + 1);
        long value = 0;
        ok = !port.empty() && port.size() <= 5;
        for (char c : port) {
            ok = ok && c >= '0' && c <= '9';
            value = value * 10 + (c - '0');
        }
        ok = ok && value >= 1 && value <= 65535;
    }
    const std::string tidied = scheme + text;
    if (!ok) {
        return "Enter just the address, like http://192.168.1.10:8178.";
    }
    if (tidied.size() + 1 > size) {
        return "That address is too long.";
    }
    std::snprintf(base, size, "%s", tidied.c_str());
    return nullptr;
}

bool is_openai(const char *base)
{
    return std::strcmp(base, kOpenAiBase) == 0;
}

void service_label(const char *base, char *out, size_t size)
{
    if (is_openai(base)) {
        std::snprintf(out, size, "OpenAI");
        return;
    }
    const char *host = std::strstr(base, "://");
    std::snprintf(out, size, "%s", host != nullptr ? host + 3 : base);
}

const char *transcription_model(const char *base)
{
    return is_openai(base) ? "gpt-4o-mini-transcribe" : "whisper-1";
}

std::string multipart_head(const char *boundary, const char *model, const char *file_name)
{
    std::string head;
    head += "--" + std::string(boundary) + "\r\nContent-Disposition: form-data; name=\"model\"\r\n\r\n";
    head += std::string(model) + "\r\n";
    head += "--" + std::string(boundary) + "\r\nContent-Disposition: form-data; name=\"file\"; filename=\"";
    head += std::string(file_name) + "\"\r\nContent-Type: audio/wav\r\n\r\n";
    return head;
}

std::string multipart_tail(const char *boundary)
{
    return "\r\n--" + std::string(boundary) + "--\r\n";
}

bool parse_transcript(const std::string &body, std::string &text)
{
    cJSON *root = cJSON_ParseWithLength(body.data(), body.size());
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(root, "text");
    const bool ok = cJSON_IsString(value);
    if (ok) {
        text = value->valuestring;
    }
    cJSON_Delete(root);
    return ok;
}

bool check_zone(const char *name, const char *rule)
{
    const size_t length = strnlen(name, 48);
    bool ok = length > 0 && length < 48;
    for (size_t i = 0; ok && i < length; ++i) {
        const char c = name[i];
        ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/' || c == '_' ||
             c == '+' || c == '-';
    }
    state::Zone zone;
    return ok && state::parse_zone(rule, zone);
}

bool check_birthday(int month, int day)
{
    constexpr int kDays[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month == 0 && day == 0) {
        return true;
    }
    return month >= 1 && month <= 12 && day >= 1 && day <= kDays[month - 1];
}

std::string wifi_qr_payload(const char *name, const char *passphrase)
{
    const auto escaped = [](const char *text) {
        std::string out;
        for (const char *c = text; *c != '\0'; ++c) {
            if (std::strchr("\\;,:\"", *c) != nullptr) {
                out += '\\';
            }
            out += *c;
        }
        return out;
    };
    return "WIFI:T:WPA;S:" + escaped(name) + ";P:" + escaped(passphrase) + ";;";
}

void key_hint(const char *key, char *out, size_t size)
{
    const size_t length = std::strlen(key);
    std::snprintf(out, size, "…%s", length >= 4 ? key + length - 4 : "");
}

void wipe(void *data, size_t size)
{
    volatile auto *bytes = static_cast<volatile uint8_t *>(data);
    while (size-- > 0) {
        *bytes++ = 0;
    }
}

}  // namespace pip::net
