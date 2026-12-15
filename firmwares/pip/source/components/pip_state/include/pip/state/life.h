#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The life counter (a tool for games like Magic: The Gathering): 2 to 4
// players, each starting at 20, 30 or 40 life. Saved as life.json, so a game
// survives sleep and restarts.
namespace pip::state {

inline constexpr int kLifeMinPlayers = 2;
inline constexpr int kLifeMaxPlayers = 4;
inline constexpr int kLifeStarts[] = {20, 30, 40};
inline constexpr int kLifeMin = -999;  // a total can go below zero in a game
inline constexpr int kLifeMax = 9999;

struct LifeGame {
    uint32_t seq = 0;      // grows with every save; the newest valid copy wins
    bool active = false;   // a game is on
    int players = 2;
    int start = 20;
    int life[kLifeMaxPlayers] = {20, 20, 20, 20};
};

// A new game: everyone at `start` (one of kLifeStarts), `players` 2 to 4.
void new_life_game(LifeGame &game, int players, int start);
// Everyone back to the starting life, the same players.
void reset_life(LifeGame &game);
// Changes a player's life by `delta`, kept within kLifeMin and kLifeMax.
// Returns the change actually made (0 for a player not in the game).
int change_life(LifeGame &game, int player, int delta);

std::string to_json(const LifeGame &game);
bool from_json(const std::string &json, LifeGame &out);
// The valid copy with the highest seq (its index in `copies`), or -1.
int load_newest(const std::vector<std::string> &copies, LifeGame &out);

}  // namespace pip::state
