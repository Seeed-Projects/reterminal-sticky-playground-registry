#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "pip/net/settings.h"

// Backups from the phone page (plan §3.13): one JSON file with Pip's own
// memories (pet.json), the Journal's timeline, the notes and lists, the
// Sudoku game, the life counter's game, the Reader's places and bookmarks,
// how the screen is held, and the settings (weather place, units, time
// zone, the user's birthday when set). Never the
// Wi-Fi details or the transcription key (§3.15). Passing state (a running
// focus session, the weather cache, the indoor history) is left out; voice
// notes stay on the card.
//
//   {"pip_backup":1,"made_at":<epoch>,"firmware":"<version>",
//    "records":{"pet.json":{...},"notes.json":{...},"sudoku.json":{...},"journal.json":{...},
//               "screen.json":{...},"life.json":{...},"reader.json":{...},"voice.json":{...}},
//    "settings":{"place":...,"latitude":...,"longitude":...,"fahrenheit":...,
//                "zone":...,"zone_rule":...,"twelve_hour":...,"birthday":{"month":M,"day":D}}}
//   ("birthday" only when one is set; older backups have none.)
//
// Host-buildable: each record is checked with its own component's parser.
namespace pip::backup {

inline constexpr const char *kRecords[] = {"pet.json",    "notes.json", "sudoku.json", "journal.json",
                                           "screen.json", "life.json",  "reader.json", "voice.json"};

struct Bundle {
    int64_t made_at = 0;  // epoch seconds; 0 when the clock was unknown
    std::string firmware;
    std::vector<std::pair<std::string, std::string>> records;  // name, contents
    bool has_settings = false;
    net::Settings settings;
};

// Whether `contents` is a record of that name its own parser accepts.
bool valid_record(const std::string &name, const std::string &contents);
// The newest valid copy among a record's stored copies (pip::storage's
// read_copies order), or "" when none is valid.
std::string newest_copy(const std::string &name, const std::vector<std::string> &copies);

std::string to_json(const Bundle &bundle);
// Checks a whole backup before anything is restored: a known format, only
// known records, each accepted by its parser, settings that make sense.
// `problem` gets a sentence for the page when it refuses.
bool from_json(const std::string &json, Bundle &out, std::string &problem);

}  // namespace pip::backup
