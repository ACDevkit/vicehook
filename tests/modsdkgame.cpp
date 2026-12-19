// The in-game check for ViceModSdk.asi: a gta6-mod-sdk mod (built on that SDK's header only) that waits for the player,
// then calls the game API once and logs a PASS or FAIL line for each call. Put it in mods\gta6-mod-sdk\.
#include "../sdk/compat/victory/victory_mod_sdk.h"

#include <cmath>
#include <cstdio>

namespace {
const victory_mod_host_api* host;
const victory_game_api* game;
int frames, ready, done, cashAt;
int64_t cashBefore = -1;

void check(const char* name, bool ok, const char* fmt = "", double a = 0, double b = 0, double c = 0) {
    char detail[160], line[256];
    snprintf(detail, sizeof(detail), fmt, a, b, c);
    snprintf(line, sizeof(line), "%s %s: %s", ok ? "PASS" : "FAIL", name, detail);
    host->log(ok ? VICTORY_MOD_LOG_INFO : VICTORY_MOD_LOG_ERROR, line);
}

void run() {
    victory_vec3 at{};
    const int pos = game->player_position(&at);
    check("player_position", pos == VICTORY_GAME_OK && (at.x || at.y), "%.1f %.1f %.1f", at.x, at.y, at.z);

    uint32_t h = 99, m = 99;
    const int set = game->set_world_time(12, 0), get = game->world_time(&h, &m);
    check("set_world_time 12:00", set == VICTORY_GAME_OK && get == VICTORY_GAME_OK && h == 12 && m <= 1, "read %.0f:%02.0f", h, m);

    victory_wallet w{};
    const int wr = game->wallet(&w);
    const int add = game->add_cash(7, &cashBefore, nullptr);
    check("wallet and add_cash 7", wr == VICTORY_GAME_OK && add == VICTORY_GAME_OK, "wallet %.0f", static_cast<double>(w.cash));

    const int give = game->give_weapon(0x63701876u, 10);  // the Duke 1922
    uint32_t gave = 0;
    check("give_weapon", give == VICTORY_GAME_OK && game->give_weapon_result(&gave) == VICTORY_GAME_OK && gave == 0x63701876u,
          "result %.0f", give);

    victory_wanted_status ws{};
    check("wanted_status", game->wanted_status(&ws) == VICTORY_GAME_OK, "level %.0f score %.0f", ws.level, ws.score);
    check("set_wanted_mode never", game->set_wanted_mode(VICTORY_WANTED_NEVER) == VICTORY_GAME_OK &&
                                      game->wanted_mode() == VICTORY_WANTED_NEVER);
    check("set_wanted_mode normal", game->set_wanted_mode(VICTORY_WANTED_NORMAL) == VICTORY_GAME_OK);

    const victory_vec3 up{at.x, at.y, at.z + 0.5f};
    const int tp = game->teleport_player(&up);
    victory_vec3 now{};
    game->player_position(&now);
    check("teleport_player", tp == VICTORY_GAME_OK && std::fabs(now.x - at.x) < 3 && std::fabs(now.y - at.y) < 3,
          "result %.0f, at %.1f %.1f", tp, now.x, now.y);

    check("set_unlimited_ammo", game->set_unlimited_ammo(1) == VICTORY_GAME_OK && game->unlimited_ammo() == 1);
    game->set_unlimited_ammo(0);
    check("vehicles unavailable", !game->available(VICTORY_GAME_FEATURE_VEHICLES) &&
                                      game->spawn_vehicle(1) == VICTORY_GAME_UNAVAILABLE);
    cashAt = frames + 120;  // the game applies the transaction a moment later
}

// About 2 s after add_cash 7: the wallet has the $7, then it goes back out.
void cashLater() {
    victory_wallet w{};
    game->wallet(&w);
    check("add_cash 7 landed", w.cash == cashBefore + 7, "%.0f -> %.0f", static_cast<double>(cashBefore), static_cast<double>(w.cash));
    int64_t after = -1;
    const int back = game->add_cash(-7, nullptr, &after);
    check("add_cash -7", back == VICTORY_GAME_OK && after == cashBefore, "back to %.0f", static_cast<double>(after));
    host->log(VICTORY_MOD_LOG_INFO, "done");
}

void VICTORY_MOD_CALL onLoad(const victory_mod_host_api* h) {
    host = h;
    game = victory_mod_game(h);
    if (!game) h->log(VICTORY_MOD_LOG_ERROR, "FAIL host: no game API");
}

// Waits for 5 s of frames with a player, then runs once.
void VICTORY_MOD_CALL onFrame(const victory_mod_frame*) {
    if (cashAt && ++frames == cashAt) cashAt = 0, cashLater();
    if (done || !game) return;
    victory_vec3 at{};
    ready = game->player_position(&at) == VICTORY_GAME_OK ? ready + 1 : 0;
    if (++frames > 60 && ready > 300) done = 1, run();
}
}  // namespace

static const victory_mod_descriptor kMod = {sizeof(kMod), VICTORY_MOD_SDK_ABI_VERSION, "ViceModSdk game check", "1.0",
                                            onLoad, onFrame, nullptr};
VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query() { return &kMod; }
