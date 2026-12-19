// A gta6-mod-sdk mod for modsdktest.exe, built on that SDK's header only. It logs what the host gave it and what each
// call answered, adds three rows and an info line, and draws a line of text each frame. Built a second time as
// modsdkbad.dll (MODSDK_BAD): a mod whose on_frame faults on its second frame.
#include "../sdk/compat/victory/victory_mod_sdk.h"

#include <cstdio>

namespace {
const victory_mod_host_api* host;
const victory_game_api* game;
const victory_menu_api* menu;
int frames;
int (*original)(int);

void say(const char* fmt, int a = 0, long long b = 0, long long c = 0) {
    char line[256];
    snprintf(line, sizeof(line), fmt, a, b, c);
    host->log(VICTORY_MOD_LOG_INFO, line);
}
int detour(int x) { return x; }

void VICTORY_MOD_CALL god(void*) { say("god %d", game->set_god_mode(1)); }
void VICTORY_MOD_CALL godValue(void*, char* out, size_t n) { snprintf(out, n, "%s", game->god_mode() ? "ON" : "OFF"); }
void VICTORY_MOD_CALL cash(void*) {
    int64_t before = -1, after = -1;
    const int r = game->add_cash(100, &before, &after);
    say("cash %d %lld %lld", r, before, after);
}
void VICTORY_MOD_CALL hour(void*, int direction, int large, int) { say("adjust %d %lld", direction, large); }
void VICTORY_MOD_CALL info(void*, char* out, size_t n) { snprintf(out, n, "Info line"); }

void VICTORY_MOD_CALL onLoad(const victory_mod_host_api* h) {
    host = h;
    game = victory_mod_game(h);
    menu = victory_mod_menu(h);
    say("on_load abi %d game %lld menu %lld", static_cast<int>(h->abi_version), game != nullptr, menu != nullptr);
#ifndef MODSDK_BAD
    const uint8_t pattern[] = {0x48, 0x8B, 0x00, 0x05};
    say("scan %d", static_cast<int>(h->scan_title(pattern, "xx?x")));
    say("hook %d", h->install_hook(reinterpret_cast<void*>(&detour), reinterpret_cast<void*>(&detour),
                                   reinterpret_cast<void**>(&original)));
    say("time %d", game->set_world_time(12, 0));
    say("bad time %d", game->set_world_time(25, 0));
    say("vehicles %d", game->available(VICTORY_GAME_FEATURE_VEHICLES));
    victory_menu_item row{};
    row.struct_size = sizeof(row);
    row.label = "God mode";
    row.on_activate = god;
    row.value = godValue;
    menu->add_item(&row);
    row = {};
    row.struct_size = sizeof(row);
    row.label = "Cash +100";
    row.on_activate = cash;
    menu->add_item(&row);
    row = {};
    row.struct_size = sizeof(row);
    row.label = "Hour";
    row.on_adjust = hour;
    menu->add_item(&row);
    menu->add_info(info, nullptr);
    menu->notify(VICTORY_MENU_GOOD, "Test Mod is on");
#endif
}

void VICTORY_MOD_CALL onFrame(const victory_mod_frame* f) {
    ++frames;
#ifdef MODSDK_BAD
    if (frames == 2) *static_cast<volatile int*>(nullptr) = 1;
#else
    if (frames == 2) say("frame %d %lld %lld", static_cast<int>(f->struct_size == sizeof(victory_mod_frame)), f->width, f->height);
    f->draw_text(10, 10, 20, 0xFFFFFFFF, "mod text");
#endif
}

void VICTORY_MOD_CALL onUnload() { say("on_unload"); }

#ifdef MODSDK_BAD
const victory_mod_descriptor kMod = {sizeof(kMod), VICTORY_MOD_SDK_ABI_VERSION, "Bad Mod", "0.1", onLoad, onFrame, onUnload};
#else
const victory_mod_descriptor kMod = {sizeof(kMod), VICTORY_MOD_SDK_ABI_VERSION, "Test Mod", "1.0", onLoad, onFrame, onUnload};
#endif
}  // namespace

VICTORY_MOD_EXPORT const victory_mod_descriptor* VICTORY_MOD_CALL victory_mod_query() { return &kMod; }
