#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Voice notes (docs/ARCHITECTURE_PLAN.md §4.1): the microphone records 16 kHz,
// 16-bit mono WAV files onto the SD card, one per note, in /sdcard/pip/voice.
// Each file's name holds when it was recorded and its size gives its length,
// so the directory is the list. A note's text, once the transcription
// service sends it, sits beside it as v<epoch>.json; notes without one are
// the ones waiting. This part is host-buildable; recorder.h is the device's.
namespace pip::voice {

inline constexpr uint32_t kRate = 16000;
inline constexpr uint32_t kBytesPerSecond = kRate * 2;
inline constexpr size_t kHeaderBytes = 512;  // padded with a JUNK chunk, so writes stay sector-aligned
inline constexpr uint32_t kMaxSeconds = 120;  // the plan's cap
inline constexpr uint32_t kMinMs = 700;       // shorter recordings are dropped as accidents
// The microphone pops at power-on and settles in 150-200 ms (spike F6): the
// first 200 ms are dropped.
inline constexpr uint32_t kSettleSamples = kRate / 5;
inline constexpr char kDir[] = "/sdcard/pip/voice";

// RIFF/WAVE, PCM 16 kHz 16-bit mono, a JUNK chunk padding the header to
// kHeaderBytes, then the data chunk header for `data_bytes` of audio.
void make_header(uint8_t *header, uint32_t data_bytes);
// The audio in a file of `file_bytes`, whatever its header says (a recording
// cut short keeps sizes of 0 until it's repaired).
uint32_t data_bytes(size_t file_bytes);
uint32_t duration_ms(uint32_t data_bytes);

// Cleans the raw microphone signal (spike F6): a 100 Hz high-pass removes the
// DC offset and a 12 Hz line, then +24 dB brings speech at ~30 cm to just
// under full scale. Clipped, never wrapped.
class Cleaner {
public:
    void reset();
    void process(int16_t *samples, size_t count);

private:
    float previous_in_ = 0;
    float previous_out_ = 0;
};

// File names: v<epoch seconds UTC>.wav; u<n>.wav when the clock was unknown.
std::string file_name(int64_t epoch, uint32_t fallback);
// True for a name made by file_name(); `epoch` is 0 for a u<n>.wav.
bool parse_name(const std::string &name, int64_t &epoch);

// A note's text: {"v":1,"text":"...","noted":false,"added":"Shopping","accepted_at":<epoch>}.
// `noted` is set once the text has been saved into Notes, and `added` names
// the list its items were added to ("" for none). `accepted_at` is when
// either first happened (0 when unknown: notes accepted before it existed).
inline constexpr size_t kMaxTextBytes = 8000;  // two minutes of fast speech fits easily
struct Transcript {
    std::string text;
    bool noted = false;
    std::string added_to;
    int64_t accepted_at = 0;
};
// Whether the note's text has been put to use: saved as a note, or its items added.
inline bool accepted(const Transcript &transcript)
{
    return transcript.noted || !transcript.added_to.empty();
}
// The transcript's file name beside a note: v123.wav -> v123.json.
std::string transcript_name(const std::string &note_name);
std::string to_json(const Transcript &transcript);
// False for anything malformed; the text is cut to kMaxTextBytes.
bool from_json(const std::string &json, Transcript &out);

struct Note {
    std::string name;
    int64_t created_at = 0;  // 0 when unknown
    uint32_t duration_ms = 0;
    bool has_text = false;   // transcribed (the text may be empty: nothing was said)
    std::string text;
    bool noted = false;      // saved into Notes
    std::string added_to;    // the list its items went to; "" for none
    int64_t accepted_at = 0; // when its text was first put to use; 0 when unknown
};

// The voice notes' own settings and counter, kept as voice.json and in
// backups (plan §4.1): how long a recording stays once its text is accepted,
// and the minutes transcribed this month.
//   {"v":1,"seq":N,"keep":0|7|30,"month":202611,"seconds":N}
inline constexpr int kKeepChoices[] = {0, 30, 7};  // days; 0 keeps recordings until deleted (the default)
struct VoiceSettings {
    uint32_t seq = 0;           // bumped by each save; the newest copy wins
    int keep_days = 0;          // one of kKeepChoices
    int usage_month = 0;        // year * 100 + month (local) the count is for; 0 before the first
    uint32_t usage_seconds = 0; // of recordings transcribed that month
};
std::string to_json(const VoiceSettings &settings);
bool from_json(const std::string &json, VoiceSettings &out);
// The newest valid copy (storage::read_copies order); its index, or -1.
int load_newest(const std::vector<std::string> &copies, VoiceSettings &out);
// The next keep choice, for a button that cycles Always, 30 days, 7 days.
int next_keep_days(int keep_days);
// Adds a transcribed recording's length to `month`'s count (year * 100 +
// month), starting afresh when the month has changed.
void add_usage(VoiceSettings &settings, int month, uint32_t seconds);
// The seconds transcribed in `month`: 0 when the count is for another one.
uint32_t usage_in(const VoiceSettings &settings, int month);
// Whether a note's recording has been kept long enough: its text was accepted
// keep_days or more ago. Never for keep_days 0, a note without accepted text,
// or an unknown time.
bool expired(const Note &note, int keep_days, int64_t now);

// A title for a note's text saved into Notes: its first words, cut at a
// space to at most max_bytes with "…" when cut; "Voice note" when empty.
std::string note_title(const std::string &text, size_t max_bytes);

// Newest first; notes without a time go last, by name.
void sort_newest_first(std::vector<Note> &notes);
// How many still wait for their text.
int waiting(const std::vector<Note> &notes);
// For the phone page: [{"name":...,"created_at":...,"duration_ms":...,
// "text":... (once transcribed),"noted":...,"added":... (when added),
// "suggest":{"list":...,"new":...,"items":[...]} (when it asks for items on
// one of `lists`, or a new one, and hasn't been added yet)}, ...]
std::string to_json(const std::vector<Note> &notes, const std::vector<std::string> &lists = {});

}  // namespace pip::voice
