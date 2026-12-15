#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The Journal's timeline (docs/ARCHITECTURE_PLAN.md §3.10): what Pip and its
// person did together, newest kept. Events are numbers only, so nothing
// personal (no network names, no note text) ends up in it. Encounters, books
// and Friends join it in later phases. Saved as journal.json.
namespace pip::state {

enum class EventKind : uint8_t {
    Hatched,       // Pip's first day
    FocusDone,     // value: minutes of focus
    SudokuSolved,  // value: level (0 Easy, 1 Medium, 2 Hard); extra: minutes played
    NetworksMet,   // value: Wi-Fi networks new to Pip
    VoiceNote,     // value: seconds recorded
    MetPip,        // value: Pips met in all (a companion, over BLE)
    MetPwnagotchi, // value: Pwnagotchis newly met this time (heard over Wi-Fi while listening)
};
inline constexpr int kEventKinds = 7;

struct Event {
    int64_t at = 0;  // epoch seconds; 0 when the clock was unknown
    EventKind kind = EventKind::Hatched;
    int32_t value = 0;
    int32_t extra = 0;
};

struct Journal {
    static constexpr size_t kMaxEvents = 300;

    uint32_t seq = 0;            // grows with every save; the newest valid copy wins
    std::vector<Event> events;   // oldest first
};

// Adds an event, forgetting the oldest past kMaxEvents.
void add_event(Journal &journal, const Event &event);
bool has_event(const Journal &journal, EventKind kind);

std::string to_json(const Journal &journal);
bool from_json(const std::string &json, Journal &out);
// The valid copy with the highest seq (its index in `copies`), or -1.
int load_newest(const std::vector<std::string> &copies, Journal &out);

}  // namespace pip::state
