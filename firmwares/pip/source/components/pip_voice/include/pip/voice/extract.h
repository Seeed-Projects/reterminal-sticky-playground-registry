#pragma once

#include <cstddef>
#include <string>
#include <vector>

// What a voice note's text asks for (docs/ARCHITECTURE_PLAN.md §4.1, the
// extract step), found by simple English phrases rather than a model, so it
// works offline and the same way every time:
//   "Add milk, eggs and bread to the shopping list."
//   "Put batteries on the hardware store list."
//   "Add to my shopping list: milk and eggs."
//   "Shopping list: milk, eggs, bread."
//   "We need milk and eggs." / "Buy coffee." / "Pick up the dry cleaning."
// Anything else stays a plain note. Host-buildable.
namespace pip::voice {

inline constexpr size_t kMaxSuggestedItems = 30;
inline constexpr size_t kMaxSuggestedItemBytes = 120;  // pip::notes::kMaxItemBytes

struct Suggestion {
    std::string list;        // a list's title as it is in Notes, or the new list's
    bool new_list = false;   // no list by that name yet
    std::vector<std::string> items;
};

// `lists`: the titles of the lists in Notes, which spoken names are matched
// against ("the shopping list" finds "Shopping"; "groceries" finds
// "Grocery"). Sentences about the first list named are merged; ones about
// other lists stay in the text. Empty `items` when nothing was found.
Suggestion suggest(const std::string &text, const std::vector<std::string> &lists);

// The list a spoken name refers to: its index in `lists`, or -1.
int match_list(const std::string &spoken, const std::vector<std::string> &lists);

}  // namespace pip::voice
