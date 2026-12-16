#include "pip/sudoku/game.h"

#include <cmath>

#include "cJSON.h"

namespace pip::sudoku {
namespace {

constexpr uint16_t kMarkBits = 0x3FE;

void remember(Move &move, const Game &game, int cell)
{
    for (const Change &change : move) {
        if (change.cell == cell) {
            return;  // the first state is the one to go back to
        }
    }
    move.push_back({static_cast<uint8_t>(cell), game.entries[cell], game.marks[cell]});
}

bool whole_number(const cJSON *item, double low, double high, double &out)
{
    if (!cJSON_IsNumber(item) || item->valuedouble < low || item->valuedouble > high ||
        item->valuedouble != std::floor(item->valuedouble)) {
        return false;
    }
    out = item->valuedouble;
    return true;
}

bool counts(const cJSON *array, std::array<int, kLevels> &out)
{
    if (!cJSON_IsArray(array) || cJSON_GetArraySize(array) != kLevels) {
        return false;
    }
    for (int i = 0; i < kLevels; ++i) {
        double value = 0;
        if (!whole_number(cJSON_GetArrayItem(array, i), 0, 1e6, value)) {
            return false;
        }
        out[i] = static_cast<int>(value);
    }
    return true;
}

}  // namespace

void start(Game &game, Level level)
{
    const int l = static_cast<int>(level);
    const int size = pack_size(level);
    game.active = size > 0;
    game.level = level;
    game.index = size > 0 ? ((game.next[l] % size) + size) % size : 0;
    game.next[l] = size > 0 ? (game.index + 1) % size : 0;
    game.givens = pack_puzzle(level, game.index);
    game.entries = {};
    game.marks = {};
    game.played_s = 0;
    game.solved = false;
    restore(game);
}

bool restore(Game &game)
{
    if (!game.active || count_solutions(game.givens, 2, &game.solution) != 1) {
        game.active = false;
        game.entries = {};
        game.marks = {};
        return false;
    }
    for (int cell = 0; cell < kCells; ++cell) {
        if (game.givens[cell] != 0 || game.entries[cell] > 9) {
            game.entries[cell] = 0;
        }
        game.marks[cell] = game.givens[cell] != 0 ? 0 : static_cast<uint16_t>(game.marks[cell] & kMarkBits);
    }
    return true;
}

uint8_t digit_at(const Game &game, int cell)
{
    return game.givens[cell] != 0 ? game.givens[cell] : game.entries[cell];
}

bool is_given(const Game &game, int cell)
{
    return game.givens[cell] != 0;
}

bool set_digit(Game &game, int cell, int digit, Move &move)
{
    if (!game.active || is_given(game, cell) || digit < 1 || digit > 9 || game.entries[cell] == digit) {
        return false;
    }
    remember(move, game, cell);
    game.entries[cell] = static_cast<uint8_t>(digit);
    game.marks[cell] = 0;
    const auto bit = static_cast<uint16_t>(1u << digit);
    for (uint8_t peer : peers(cell)) {
        if (game.marks[peer] & bit) {
            remember(move, game, peer);
            game.marks[peer] &= static_cast<uint16_t>(~bit);
        }
    }
    return true;
}

bool toggle_mark(Game &game, int cell, int digit, Move &move)
{
    if (!game.active || is_given(game, cell) || game.entries[cell] != 0 || digit < 1 || digit > 9) {
        return false;
    }
    remember(move, game, cell);
    game.marks[cell] ^= static_cast<uint16_t>(1u << digit);
    return true;
}

bool erase(Game &game, int cell, Move &move)
{
    if (!game.active || is_given(game, cell) || (game.entries[cell] == 0 && game.marks[cell] == 0)) {
        return false;
    }
    remember(move, game, cell);
    if (game.entries[cell] != 0) {
        game.entries[cell] = 0;
    } else {
        game.marks[cell] = 0;
    }
    return true;
}

void undo(Game &game, const Move &move)
{
    for (const Change &change : move) {
        game.entries[change.cell] = change.entry;
        game.marks[change.cell] = change.marks;
    }
}

std::bitset<kCells> conflicts(const Game &game)
{
    std::bitset<kCells> out;
    for (int cell = 0; cell < kCells; ++cell) {
        const uint8_t digit = digit_at(game, cell);
        if (digit == 0) {
            continue;
        }
        for (uint8_t peer : peers(cell)) {
            if (digit_at(game, peer) == digit) {
                out.set(cell);
                break;
            }
        }
    }
    return out;
}

int placed(const Game &game, int digit)
{
    int count = 0;
    for (int cell = 0; cell < kCells; ++cell) {
        count += digit_at(game, cell) == digit ? 1 : 0;
    }
    return count;
}

bool take_solved(Game &game)
{
    if (!game.active || game.solved) {
        return false;
    }
    for (int cell = 0; cell < kCells; ++cell) {
        if (digit_at(game, cell) != game.solution[cell]) {
            return false;
        }
    }
    game.solved = true;
    ++game.wins[static_cast<int>(game.level)];
    return true;
}

std::string to_json(const Game &game)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", 1);
    cJSON_AddNumberToObject(root, "seq", game.seq);
    cJSON_AddBoolToObject(root, "active", game.active);
    cJSON_AddNumberToObject(root, "level", static_cast<int>(game.level));
    cJSON_AddNumberToObject(root, "index", game.index);
    cJSON_AddStringToObject(root, "givens", to_text(game.givens).c_str());
    cJSON_AddStringToObject(root, "entries", to_text(game.entries).c_str());
    cJSON *marks = cJSON_AddArrayToObject(root, "marks");
    for (uint16_t mark : game.marks) {
        cJSON_AddItemToArray(marks, cJSON_CreateNumber(mark));
    }
    cJSON_AddNumberToObject(root, "played_s", game.played_s);
    cJSON_AddBoolToObject(root, "solved", game.solved);
    cJSON *next = cJSON_AddArrayToObject(root, "next");
    cJSON *wins = cJSON_AddArrayToObject(root, "wins");
    for (int l = 0; l < kLevels; ++l) {
        cJSON_AddItemToArray(next, cJSON_CreateNumber(game.next[l]));
        cJSON_AddItemToArray(wins, cJSON_CreateNumber(game.wins[l]));
    }
    char *text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

bool from_json(const std::string &json, Game &out)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    Game game;
    double value = 0;
    const cJSON *givens = cJSON_GetObjectItemCaseSensitive(root, "givens");
    const cJSON *entries = cJSON_GetObjectItemCaseSensitive(root, "entries");
    const cJSON *marks = cJSON_GetObjectItemCaseSensitive(root, "marks");
    const cJSON *active = cJSON_GetObjectItemCaseSensitive(root, "active");
    const cJSON *solved = cJSON_GetObjectItemCaseSensitive(root, "solved");
    bool ok = whole_number(cJSON_GetObjectItemCaseSensitive(root, "v"), 1, 1, value) &&
              whole_number(cJSON_GetObjectItemCaseSensitive(root, "seq"), 0, 4294967295.0, value);
    game.seq = static_cast<uint32_t>(value);
    ok = ok && whole_number(cJSON_GetObjectItemCaseSensitive(root, "level"), 0, kLevels - 1, value);
    game.level = static_cast<Level>(static_cast<int>(value));
    ok = ok && whole_number(cJSON_GetObjectItemCaseSensitive(root, "index"), 0, 1e6, value);
    game.index = static_cast<int>(value);
    ok = ok && whole_number(cJSON_GetObjectItemCaseSensitive(root, "played_s"), 0, 4294967295.0, value);
    game.played_s = static_cast<uint32_t>(value);
    ok = ok && cJSON_IsBool(active) && cJSON_IsBool(solved) && cJSON_IsString(givens) && cJSON_IsString(entries) &&
         from_text(givens->valuestring, game.givens) && from_text(entries->valuestring, game.entries) &&
         cJSON_IsArray(marks) && cJSON_GetArraySize(marks) == kCells &&
         counts(cJSON_GetObjectItemCaseSensitive(root, "next"), game.next) &&
         counts(cJSON_GetObjectItemCaseSensitive(root, "wins"), game.wins);
    for (int cell = 0; ok && cell < kCells; ++cell) {
        ok = whole_number(cJSON_GetArrayItem(marks, cell), 0, 0xFFFF, value);
        game.marks[cell] = static_cast<uint16_t>(value);
    }
    game.active = cJSON_IsTrue(active);
    game.solved = cJSON_IsTrue(solved);
    cJSON_Delete(root);
    if (!ok) {
        return false;
    }
    restore(game);  // checks the givens make a puzzle; clears the game if not
    out = game;
    return true;
}

int load_newest(const std::vector<std::string> &copies, Game &out)
{
    int best = -1;
    Game newest;
    for (size_t i = 0; i < copies.size(); ++i) {
        Game candidate;
        if (!copies[i].empty() && from_json(copies[i], candidate) && (best < 0 || candidate.seq > newest.seq)) {
            best = static_cast<int>(i);
            newest = candidate;
        }
    }
    if (best >= 0) {
        out = newest;
    }
    return best;
}

}  // namespace pip::sudoku
