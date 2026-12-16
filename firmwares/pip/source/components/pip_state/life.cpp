#include "pip/state/life.h"

#include <algorithm>
#include <cmath>

#include "cJSON.h"

namespace pip::state {
namespace {

bool valid_start(int start)
{
    return std::find(std::begin(kLifeStarts), std::end(kLifeStarts), start) != std::end(kLifeStarts);
}

bool whole(const cJSON *item, double low, double high, int &out)
{
    if (!cJSON_IsNumber(item) || item->valuedouble < low || item->valuedouble > high ||
        item->valuedouble != std::floor(item->valuedouble)) {
        return false;
    }
    out = static_cast<int>(item->valuedouble);
    return true;
}

}  // namespace

void new_life_game(LifeGame &game, int players, int start)
{
    game.players = std::clamp(players, kLifeMinPlayers, kLifeMaxPlayers);
    game.start = valid_start(start) ? start : kLifeStarts[0];
    game.active = true;
    reset_life(game);
}

void reset_life(LifeGame &game)
{
    std::fill(std::begin(game.life), std::end(game.life), game.start);
}

int change_life(LifeGame &game, int player, int delta)
{
    if (player < 0 || player >= game.players) {
        return 0;
    }
    const int before = game.life[player];
    game.life[player] = std::clamp(before + delta, kLifeMin, kLifeMax);
    return game.life[player] - before;
}

// {"v":1,"seq":N,"active":true,"players":4,"start":40,"life":[40,38,40,35]}
std::string to_json(const LifeGame &game)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "v", 1);
    cJSON_AddNumberToObject(root, "seq", game.seq);
    cJSON_AddBoolToObject(root, "active", game.active);
    cJSON_AddNumberToObject(root, "players", game.players);
    cJSON_AddNumberToObject(root, "start", game.start);
    cJSON *life = cJSON_AddArrayToObject(root, "life");
    for (int player = 0; player < game.players; ++player) {
        cJSON_AddItemToArray(life, cJSON_CreateNumber(game.life[player]));
    }
    char *text = cJSON_PrintUnformatted(root);
    std::string out = text != nullptr ? text : "";
    cJSON_free(text);
    cJSON_Delete(root);
    return out;
}

bool from_json(const std::string &json, LifeGame &out)
{
    cJSON *root = cJSON_ParseWithLength(json.data(), json.size());
    const cJSON *life = cJSON_GetObjectItemCaseSensitive(root, "life");
    LifeGame game;
    int version = 0;
    int seq = 0;
    bool ok = whole(cJSON_GetObjectItemCaseSensitive(root, "v"), 1, 1, version) &&
              whole(cJSON_GetObjectItemCaseSensitive(root, "seq"), 0, 2147483647.0, seq) &&
              cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(root, "active")) &&
              whole(cJSON_GetObjectItemCaseSensitive(root, "players"), kLifeMinPlayers, kLifeMaxPlayers,
                    game.players) &&
              whole(cJSON_GetObjectItemCaseSensitive(root, "start"), 1, kLifeMax, game.start) &&
              valid_start(game.start) && cJSON_IsArray(life) && cJSON_GetArraySize(life) == game.players;
    for (int player = 0; ok && player < game.players; ++player) {
        ok = whole(cJSON_GetArrayItem(life, player), kLifeMin, kLifeMax, game.life[player]);
    }
    if (ok) {
        game.seq = static_cast<uint32_t>(seq);
        game.active = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "active"));
        for (int player = game.players; player < kLifeMaxPlayers; ++player) {
            game.life[player] = game.start;
        }
        out = game;
    }
    cJSON_Delete(root);
    return ok;
}

int load_newest(const std::vector<std::string> &copies, LifeGame &out)
{
    int best = -1;
    LifeGame newest;
    for (size_t i = 0; i < copies.size(); ++i) {
        LifeGame candidate;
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

}  // namespace pip::state
