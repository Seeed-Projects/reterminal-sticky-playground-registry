#include "pip/voice/extract.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace pip::voice {
namespace {

constexpr size_t kMaxListWords = 4;    // "the hardware store list"; longer is a sentence
constexpr size_t kMaxItemWords = 8;    // longer is a sentence, not an item
constexpr size_t kMaxTitleBytes = 40;  // a new list's title

bool is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool is_letter(char c)
{
    return std::isalpha(static_cast<unsigned char>(c)) != 0;
}

// ASCII only, so positions in the copy are positions in the original.
std::string lower(const std::string &text)
{
    std::string out = text;
    for (char &c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool starts_with(const std::string &text, const char *prefix)
{
    return text.compare(0, std::strlen(prefix), prefix) == 0;
}

bool ends_with(const std::string &text, const char *suffix)
{
    const size_t length = std::strlen(suffix);
    return text.size() >= length && text.compare(text.size() - length, length, suffix) == 0;
}

// Spaces and the punctuation around a phrase.
void trim(std::string &text, const char *also = ".,;:!?-")
{
    size_t start = 0;
    while (start < text.size() && (is_space(text[start]) || std::strchr(also, text[start]) != nullptr)) {
        ++start;
    }
    size_t end = text.size();
    while (end > start && (is_space(text[end - 1]) || std::strchr(also, text[end - 1]) != nullptr)) {
        --end;
    }
    text = text.substr(start, end - start);
}

size_t word_count(const std::string &text)
{
    size_t words = 0;
    bool in_word = false;
    for (char c : text) {
        if (!is_space(c) && !in_word) {
            ++words;
        }
        in_word = !is_space(c);
    }
    return words;
}

// Takes the first of `prefixes` that `text` starts with (case-insensitively),
// as many times as they keep matching.
void strip_leading(std::string &text, std::initializer_list<const char *> prefixes)
{
    for (bool again = true; again;) {
        again = false;
        trim(text, ",");
        const std::string lowered = lower(text);
        for (const char *prefix : prefixes) {
            if (starts_with(lowered, prefix)) {
                text.erase(0, std::strlen(prefix));
                again = true;
                break;
            }
        }
    }
}

// Sentences end at . ! ? or a new line; a dot between digits (1.5) doesn't end one.
std::vector<std::string> sentences(const std::string &text)
{
    std::vector<std::string> out;
    std::string current;
    for (size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        const bool decimal = c == '.' && i > 0 && i + 1 < text.size() &&
                             std::isdigit(static_cast<unsigned char>(text[i - 1])) &&
                             std::isdigit(static_cast<unsigned char>(text[i + 1]));
        if ((c == '.' || c == '!' || c == '?' || c == '\n') && !decimal) {
            out.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    out.push_back(current);
    return out;
}

// "the shopping list" -> "shopping"
std::string list_phrase(const std::string &spoken)
{
    std::string phrase = lower(spoken);
    trim(phrase);
    strip_leading(phrase, {"the ", "my ", "our ", "your ", "a "});
    if (phrase == "list") {
        return std::string();
    }
    if (ends_with(phrase, " list")) {
        phrase.resize(phrase.size() - 5);
    }
    trim(phrase);
    return phrase;
}

std::string title_key(const std::string &title)
{
    std::string key = lower(title);
    trim(key);
    if (ends_with(key, " list")) {
        key.resize(key.size() - 5);
    }
    trim(key);
    return key;
}

// One word against another, allowing a plural: grocery/groceries, egg/eggs, box/boxes.
bool same_word(const std::string &a, const std::string &b)
{
    if (a == b || a + "s" == b || b + "s" == a || a + "es" == b || b + "es" == a) {
        return true;
    }
    const auto ies = [](const std::string &plural, const std::string &single) {
        return ends_with(plural, "ies") && !single.empty() && single.back() == 'y' &&
               plural.compare(0, plural.size() - 3, single, 0, single.size() - 1) == 0;
    };
    return ies(a, b) || ies(b, a);
}

// The items in "milk, eggs, and bread": split at commas, semicolons, "and",
// "&" and "plus". Empty when a piece reads like a sentence instead. After
// "list:" Whisper capitalizes the first item as a sentence's start
// ("Shopping list: Milk"), so `lower_first` undoes that; elsewhere a capital
// is a name ("Dune") and stays.
std::vector<std::string> split_items(std::string text, bool lower_first)
{
    trim(text);
    std::vector<std::string> pieces;
    const std::string lowered = lower(text);
    size_t start = 0;
    size_t i = 0;
    const char *separators[] = {",", ";", " and ", " & ", " plus ", " as well as "};
    while (i <= text.size()) {
        size_t length = 0;
        if (i < text.size()) {
            for (const char *separator : separators) {
                if (lowered.compare(i, std::strlen(separator), separator) == 0) {
                    length = std::strlen(separator);
                    break;
                }
            }
        }
        if (i == text.size() || length > 0) {
            pieces.push_back(text.substr(start, i - start));
            i += length > 0 ? length : 1;
            start = i;
        } else {
            ++i;
        }
    }
    std::vector<std::string> items;
    for (std::string item : pieces) {
        strip_leading(item, {"and ", "also ", "some ", "the ", "a ", "an "});
        trim(item);
        if (item.empty()) {
            continue;
        }
        if (word_count(item) > kMaxItemWords) {
            return {};
        }
        // "Milk", but never "AA batteries".
        if (lower_first && items.empty() && item.size() > 1 && std::isupper(static_cast<unsigned char>(item[0])) &&
            std::islower(static_cast<unsigned char>(item[1]))) {
            item[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(item[0])));
        }
        if (item.size() > kMaxSuggestedItemBytes) {
            size_t cut = kMaxSuggestedItemBytes;
            while (cut > 0 && (static_cast<uint8_t>(item[cut]) & 0xC0) == 0x80) {
                --cut;  // not in the middle of a character
            }
            item.resize(cut);
        }
        items.push_back(item);
    }
    return items;
}

// "list" as a word in `lowered` from `from` on: its position, or npos.
size_t find_list_word(const std::string &lowered, size_t from = 0)
{
    for (size_t at = lowered.find("list", from); at != std::string::npos; at = lowered.find("list", at + 1)) {
        const bool before = at == 0 || !is_letter(lowered[at - 1]);
        const bool after = at + 4 >= lowered.size() || !is_letter(lowered[at + 4]);
        if (before && after) {
            return at;
        }
    }
    return std::string::npos;
}

// What one sentence asks for: the list as spoken (empty for "the shopping",
// from "we need...") and the text holding the items.
struct Request {
    std::string list;
    bool shopping = false;
    std::string items;
    bool after_colon = false;  // "shopping list: Milk, ..."
};

bool parse(const std::string &sentence, const std::vector<std::string> &lists, Request &out)
{
    std::string text = sentence;
    strip_leading(text, {"please ", "can you ", "could you ", "would you ", "will you ", "hey pip, ", "hey pip ",
                         "pip, ", "pip ", "okay, ", "okay ", "ok, ", "ok ", "also ", "and ", "so, ", "so ", "oh, ",
                         "oh ", "um, ", "um ", "uh, ", "uh "});
    trim(text);
    const std::string lowered = lower(text);
    // How well the words after "to" or "on" name a list: one Pip has (3),
    // "the/my ... list" (2), "... list" (1), or not at all (0). Names can hold
    // those words themselves ("Books to read").
    const auto list_score = [&](const std::string &tail) {
        if (match_list(tail, lists) >= 0) {
            return 3;
        }
        const std::string lowered_tail = lower(tail);
        if (!ends_with(lowered_tail, "list") || find_list_word(lowered_tail) == std::string::npos) {
            return 0;
        }
        return starts_with(lowered_tail, "the ") || starts_with(lowered_tail, "my ") ||
                       starts_with(lowered_tail, "our ")
                   ? 2
                   : 1;
    };

    for (const char *verb : {"add ", "put ", "stick ", "throw "}) {
        if (!starts_with(lowered, verb)) {
            continue;
        }
        const size_t rest = std::strlen(verb);
        // "add to my shopping list: milk and eggs"
        for (const char *preposition : {"to ", "on ", "onto ", "in "}) {
            if (lowered.compare(rest, std::strlen(preposition), preposition) == 0) {
                const size_t name = rest + std::strlen(preposition);
                const size_t word = find_list_word(lowered, name);
                if (word != std::string::npos) {
                    out.list = text.substr(name, word - name);
                    out.items = text.substr(word + 4);
                    return true;
                }
            }
        }
        // "add milk and eggs to the shopping list": the "to" or "on" that best
        // names a list, the last of equals (so items keep their own "to").
        size_t best = std::string::npos;
        size_t best_length = 0;
        int best_score = 0;
        for (const char *separator : {" to ", " onto ", " on ", " in "}) {
            const size_t length = std::strlen(separator);
            for (size_t at = lowered.find(separator, rest); at != std::string::npos;
                 at = lowered.find(separator, at + 1)) {
                const int score = list_score(text.substr(at + length));
                if (score > best_score || (score == best_score && score > 0 && at > best)) {
                    best = at;
                    best_length = length;
                    best_score = score;
                }
            }
        }
        if (best != std::string::npos) {
            out.list = text.substr(best + best_length);
            out.items = text.substr(rest, best - rest);
            return true;
        }
        return false;
    }

    // "shopping list: milk, eggs, bread"
    const size_t word = find_list_word(lowered);
    if (word != std::string::npos) {
        size_t after = word + 4;
        while (after < lowered.size() && lowered[after] == ' ') {
            ++after;
        }
        if (after < lowered.size() && (lowered[after] == ':' || lowered[after] == ',' || lowered[after] == '-')) {
            std::string name = text.substr(0, word);
            strip_leading(name, {"for ", "on ", "to ", "in "});
            // A list's name, not a sentence about one ("I made a list, ...").
            const std::string phrase = list_phrase(name);
            const bool named = match_list(name, lists) >= 0 ||
                               (word_count(phrase) >= 1 && word_count(phrase) <= 3 &&
                                !starts_with(phrase, "i ") && !starts_with(phrase, "we ") &&
                                !starts_with(phrase, "you ") && !starts_with(phrase, "it ") &&
                                !starts_with(phrase, "this ") && !starts_with(phrase, "that "));
            if (named) {
                out.list = name;
                out.items = text.substr(after + 1);
                out.after_colon = true;
                return true;
            }
        }
    }

    // "we need milk", "buy coffee": the shopping.
    for (const char *lead : {"we need ", "i need ", "we're out of ", "we are out of ", "we're low on ", "we are low on ",
                             "buy ", "pick up ", "grab "}) {
        if (starts_with(lowered, lead)) {
            if (starts_with(lowered.substr(std::strlen(lead)), "to ")) {
                return false;  // "I need to call the dentist"
            }
            out.shopping = true;
            out.items = text.substr(std::strlen(lead));
            return true;
        }
    }
    return false;
}

}  // namespace

int match_list(const std::string &spoken, const std::vector<std::string> &lists)
{
    const std::string phrase = list_phrase(spoken);
    if (phrase.empty()) {
        return lists.size() == 1 ? 0 : -1;  // "the list": the only one there is
    }
    for (size_t i = 0; i < lists.size(); ++i) {
        if (title_key(lists[i]) == phrase) {
            return static_cast<int>(i);
        }
    }
    for (size_t i = 0; i < lists.size(); ++i) {
        if (same_word(title_key(lists[i]), phrase)) {
            return static_cast<int>(i);
        }
    }
    // "hardware" for "Hardware store", or the other way round.
    for (size_t i = 0; i < lists.size(); ++i) {
        const std::string key = title_key(lists[i]);
        if (!key.empty() && (starts_with(key, (phrase + " ").c_str()) || starts_with(phrase, (key + " ").c_str()))) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

Suggestion suggest(const std::string &text, const std::vector<std::string> &lists)
{
    Suggestion out;
    for (const std::string &sentence : sentences(text)) {
        Request request;
        if (!parse(sentence, lists, request)) {
            continue;
        }
        const std::vector<std::string> items = split_items(request.items, request.after_colon);
        if (items.empty()) {
            continue;
        }
        std::string title;
        bool new_list = false;
        int index = -1;
        if (request.shopping) {
            for (const char *name : {"shopping", "groceries"}) {
                if (index < 0) {
                    index = match_list(name, lists);
                }
            }
            title = index >= 0 ? lists[index] : "Shopping";
        } else {
            index = match_list(request.list, lists);
            if (index >= 0) {
                title = lists[index];
            } else {
                title = list_phrase(request.list);
                if (title.empty() || word_count(title) > kMaxListWords || title.size() > kMaxTitleBytes) {
                    continue;
                }
                title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
            }
        }
        new_list = index < 0;
        if (out.items.empty()) {
            out.list = title;
            out.new_list = new_list;
        } else if (lower(title) != lower(out.list)) {
            continue;  // another list: left in the text
        }
        for (const std::string &item : items) {
            const std::string key = lower(item);
            const bool known = std::any_of(out.items.begin(), out.items.end(),
                                           [&](const std::string &have) { return lower(have) == key; });
            if (!known && out.items.size() < kMaxSuggestedItems) {
                out.items.push_back(item);
            }
        }
    }
    return out;
}

}  // namespace pip::voice
