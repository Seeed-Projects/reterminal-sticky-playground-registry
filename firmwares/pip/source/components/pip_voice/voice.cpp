#include "pip/voice/voice.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "cJSON.h"
#include "pip/voice/extract.h"

namespace pip::voice {
namespace {

// One-pole high-pass at 100 Hz for 16 kHz: a = RC / (RC + dt).
constexpr float kHighPass = 0.96222f;
constexpr float kGain = 15.849f;  // +24 dB

void put16(uint8_t *at, uint16_t value)
{
    at[0] = static_cast<uint8_t>(value);
    at[1] = static_cast<uint8_t>(value >> 8);
}

void put32(uint8_t *at, uint32_t value)
{
    for (int i = 0; i < 4; ++i) {
        at[i] = static_cast<uint8_t>(value >> (8 * i));
    }
}

}  // namespace

void make_header(uint8_t *header, uint32_t data_bytes)
{
    std::memset(header, 0, kHeaderBytes);
    std::memcpy(header, "RIFF", 4);
    put32(header + 4, static_cast<uint32_t>(kHeaderBytes - 8 + data_bytes));
    std::memcpy(header + 8, "WAVEfmt ", 8);
    put32(header + 16, 16);
    put16(header + 20, 1);  // PCM
    put16(header + 22, 1);  // mono
    put32(header + 24, kRate);
    put32(header + 28, kBytesPerSecond);
    put16(header + 32, 2);
    put16(header + 34, 16);
    std::memcpy(header + 36, "JUNK", 4);
    put32(header + 40, static_cast<uint32_t>(kHeaderBytes - 52));
    std::memcpy(header + kHeaderBytes - 8, "data", 4);
    put32(header + kHeaderBytes - 4, data_bytes);
}

uint32_t data_bytes(size_t file_bytes)
{
    return file_bytes > kHeaderBytes ? static_cast<uint32_t>((file_bytes - kHeaderBytes) & ~static_cast<size_t>(1)) : 0;
}

uint32_t duration_ms(uint32_t data_bytes)
{
    return static_cast<uint32_t>(static_cast<uint64_t>(data_bytes) * 1000 / kBytesPerSecond);
}

void Cleaner::reset()
{
    previous_in_ = 0;
    previous_out_ = 0;
}

void Cleaner::process(int16_t *samples, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        const float in = samples[i];
        const float out = kHighPass * (previous_out_ + in - previous_in_);
        previous_in_ = in;
        previous_out_ = out;
        samples[i] = static_cast<int16_t>(std::clamp(std::lround(out * kGain), -32768L, 32767L));
    }
}

std::string file_name(int64_t epoch, uint32_t fallback)
{
    char name[32];
    if (epoch > 0) {
        std::snprintf(name, sizeof(name), "v%lld.wav", static_cast<long long>(epoch));
    } else {
        std::snprintf(name, sizeof(name), "u%u.wav", static_cast<unsigned>(fallback));
    }
    return name;
}

bool parse_name(const std::string &name, int64_t &epoch)
{
    // [uv], 1 to 12 digits, ".wav": nothing else is a voice note (and nothing
    // else can be reached through the phone page).
    if (name.size() < 6 || name.size() > 17 || (name[0] != 'v' && name[0] != 'u') ||
        name.compare(name.size() - 4, 4, ".wav") != 0) {
        return false;
    }
    int64_t value = 0;
    for (size_t i = 1; i < name.size() - 4; ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return false;
        }
        value = value * 10 + (name[i] - '0');
    }
    epoch = name[0] == 'v' ? value : 0;
    return name[0] == 'u' || value > 0;
}

std::string transcript_name(const std::string &note_name)
{
    return note_name.substr(0, note_name.size() - 4) + ".json";
}

std::string to_json(const Transcript &transcript)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", 1);
    cJSON_AddStringToObject(root, "text", transcript.text.c_str());
    cJSON_AddBoolToObject(root, "noted", transcript.noted);
    if (!transcript.added_to.empty()) {
        cJSON_AddStringToObject(root, "added", transcript.added_to.c_str());
    }
    if (transcript.accepted_at > 0) {
        cJSON_AddNumberToObject(root, "accepted_at", static_cast<double>(transcript.accepted_at));
    }
    char *text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

bool from_json(const std::string &json, Transcript &out)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "v");
    const cJSON *text = cJSON_GetObjectItemCaseSensitive(root, "text");
    const cJSON *noted = cJSON_GetObjectItemCaseSensitive(root, "noted");
    const cJSON *added = cJSON_GetObjectItemCaseSensitive(root, "added");
    const cJSON *accepted_at = cJSON_GetObjectItemCaseSensitive(root, "accepted_at");
    const bool ok = cJSON_IsNumber(version) && version->valuedouble == 1 && cJSON_IsString(text) &&
                    (noted == nullptr || cJSON_IsBool(noted)) && (added == nullptr || cJSON_IsString(added)) &&
                    (accepted_at == nullptr || (cJSON_IsNumber(accepted_at) && accepted_at->valuedouble >= 0));
    if (ok) {
        out.text = text->valuestring;
        if (out.text.size() > kMaxTextBytes) {
            size_t cut = kMaxTextBytes;
            while (cut > 0 && (static_cast<uint8_t>(out.text[cut]) & 0xC0) == 0x80) {
                --cut;  // not in the middle of a character
            }
            out.text.resize(cut);
        }
        out.noted = cJSON_IsTrue(noted);
        out.added_to = cJSON_IsString(added) ? added->valuestring : "";
        out.accepted_at = accepted_at != nullptr ? static_cast<int64_t>(accepted_at->valuedouble) : 0;
    }
    cJSON_Delete(root);
    return ok;
}

namespace {

bool known_keep(int days)
{
    for (int choice : kKeepChoices) {
        if (choice == days) {
            return true;
        }
    }
    return false;
}

}  // namespace

std::string to_json(const VoiceSettings &settings)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", 1);
    cJSON_AddNumberToObject(root, "seq", settings.seq);
    cJSON_AddNumberToObject(root, "keep", settings.keep_days);
    cJSON_AddNumberToObject(root, "month", settings.usage_month);
    cJSON_AddNumberToObject(root, "seconds", settings.usage_seconds);
    char *text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

bool from_json(const std::string &json, VoiceSettings &out)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "v");
    const cJSON *seq = cJSON_GetObjectItemCaseSensitive(root, "seq");
    const cJSON *keep = cJSON_GetObjectItemCaseSensitive(root, "keep");
    const cJSON *month = cJSON_GetObjectItemCaseSensitive(root, "month");
    const cJSON *seconds = cJSON_GetObjectItemCaseSensitive(root, "seconds");
    const bool ok = cJSON_IsNumber(version) && version->valuedouble == 1 && cJSON_IsNumber(seq) &&
                    seq->valuedouble >= 0 && cJSON_IsNumber(keep) && known_keep(keep->valueint) &&
                    cJSON_IsNumber(month) && month->valuedouble >= 0 && month->valuedouble <= 999912 &&
                    cJSON_IsNumber(seconds) && seconds->valuedouble >= 0 && seconds->valuedouble <= 4.0e9;
    if (ok) {
        out.seq = static_cast<uint32_t>(seq->valuedouble);
        out.keep_days = keep->valueint;
        out.usage_month = month->valueint;
        out.usage_seconds = static_cast<uint32_t>(seconds->valuedouble);
    }
    cJSON_Delete(root);
    return ok;
}

int load_newest(const std::vector<std::string> &copies, VoiceSettings &out)
{
    int best = -1;
    VoiceSettings newest;
    for (size_t i = 0; i < copies.size(); ++i) {
        VoiceSettings candidate;
        if (!copies[i].empty() && from_json(copies[i], candidate) && (best < 0 || candidate.seq > newest.seq)) {
            newest = candidate;
            best = static_cast<int>(i);
        }
    }
    if (best >= 0) {
        out = newest;
    }
    return best;
}

int next_keep_days(int keep_days)
{
    constexpr int kChoices = sizeof(kKeepChoices) / sizeof(kKeepChoices[0]);
    for (int i = 0; i < kChoices; ++i) {
        if (kKeepChoices[i] == keep_days) {
            return kKeepChoices[(i + 1) % kChoices];
        }
    }
    return kKeepChoices[0];
}

void add_usage(VoiceSettings &settings, int month, uint32_t seconds)
{
    if (month <= 0) {
        return;  // no clock: no month to count it in
    }
    if (settings.usage_month != month) {
        settings.usage_month = month;
        settings.usage_seconds = 0;
    }
    settings.usage_seconds += seconds;
}

uint32_t usage_in(const VoiceSettings &settings, int month)
{
    return month > 0 && settings.usage_month == month ? settings.usage_seconds : 0;
}

bool expired(const Note &note, int keep_days, int64_t now)
{
    if (keep_days <= 0 || now <= 0 || note.accepted_at <= 0 || !note.has_text ||
        (!note.noted && note.added_to.empty())) {
        return false;
    }
    return now - note.accepted_at >= static_cast<int64_t>(keep_days) * 86400;
}

std::string note_title(const std::string &text, size_t max_bytes)
{
    std::string title = text.substr(0, text.find('\n'));
    while (!title.empty() && title.back() == ' ') {
        title.pop_back();
    }
    if (title.empty()) {
        return "Voice note";
    }
    if (title.size() <= max_bytes) {
        return title;
    }
    static constexpr char kEllipsis[] = "\xE2\x80\xA6";  // …
    size_t cut = title.rfind(' ', max_bytes - 3);
    if (cut == std::string::npos || cut == 0) {
        cut = max_bytes - 3;
        while (cut > 0 && (static_cast<uint8_t>(title[cut]) & 0xC0) == 0x80) {
            --cut;  // not in the middle of a character
        }
    }
    title.resize(cut);
    while (!title.empty() && (title.back() == ' ' || title.back() == ',')) {
        title.pop_back();
    }
    return title + kEllipsis;
}

int waiting(const std::vector<Note> &notes)
{
    return static_cast<int>(std::count_if(notes.begin(), notes.end(), [](const Note &note) { return !note.has_text; }));
}

void sort_newest_first(std::vector<Note> &notes)
{
    std::sort(notes.begin(), notes.end(), [](const Note &a, const Note &b) {
        if ((a.created_at > 0) != (b.created_at > 0)) {
            return a.created_at > 0;
        }
        return a.created_at != b.created_at ? a.created_at > b.created_at : a.name > b.name;
    });
}

std::string to_json(const std::vector<Note> &notes, const std::vector<std::string> &lists)
{
    cJSON *list = cJSON_CreateArray();
    for (const Note &note : notes) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "name", note.name.c_str());
        cJSON_AddNumberToObject(item, "created_at", static_cast<double>(note.created_at));
        cJSON_AddNumberToObject(item, "duration_ms", note.duration_ms);
        if (note.has_text) {
            cJSON_AddStringToObject(item, "text", note.text.c_str());
        }
        cJSON_AddBoolToObject(item, "noted", note.noted);
        if (!note.added_to.empty()) {
            cJSON_AddStringToObject(item, "added", note.added_to.c_str());
        } else if (note.has_text) {
            const Suggestion suggestion = suggest(note.text, lists);
            if (!suggestion.items.empty()) {
                cJSON *wanted = cJSON_AddObjectToObject(item, "suggest");
                cJSON_AddStringToObject(wanted, "list", suggestion.list.c_str());
                cJSON_AddBoolToObject(wanted, "new", suggestion.new_list);
                cJSON *items = cJSON_AddArrayToObject(wanted, "items");
                for (const std::string &entry : suggestion.items) {
                    cJSON_AddItemToArray(items, cJSON_CreateString(entry.c_str()));
                }
            }
        }
        cJSON_AddItemToArray(list, item);
    }
    char *text = cJSON_PrintUnformatted(list);
    std::string out = text != nullptr ? text : "[]";
    cJSON_free(text);
    cJSON_Delete(list);
    return out;
}

}  // namespace pip::voice
