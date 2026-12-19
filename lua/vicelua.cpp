// ViceLua.asi: Lua mods (docs/lua-api.md) without ViceMenu. It runs every scripts\<mod>\main.lua beside it with the
// same host ViceMenu has (menu/luahost.cpp), so the mods work under any menu, Kerosene's too, or none.
// With ViceMenu.asi loaded it stands aside: ViceMenu runs the mods then, with its pages, so no mod runs twice.
// Without ViceMenu, a mod's pages (vh.page, vh.settings) are not shown, and vh.ask_text gets no answer.
#include <windows.h>

#include "../menu/hookgame.h"
#include "runner.h"

namespace {

HMODULE g_module;
HookGame g_game("ViceLua");
vl::Runner g_run{g_game};

std::wstring myFolder() {
    wchar_t p[MAX_PATH];
    const std::wstring s(p, GetModuleFileNameW(g_module, p, MAX_PATH));
    return s.substr(0, s.find_last_of(L"\\/") + 1);
}

// ViceHook looks for missions only while someone subscribes to mission_started or mission_ended by name, so these
// two are held while a mod listens for them. The "*" one made at start hands every event on.
void tickMissionEvents() {
    static int subs[2];
    static auto sub = hookProc<decltype(::eventSubscribe)>("eventSubscribe");
    static auto unsub = hookProc<decltype(::eventUnsubscribe)>("eventUnsubscribe");
    if (!sub || !unsub) return;
    const bool want = g_run.host && (g_run.host->wantsEvent("mission_started") || g_run.host->wantsEvent("mission_ended"));
    if (want == (subs[0] != 0)) return;
    static const char* const names[] = {"mission_started", "mission_ended"};
    for (int i = 0; i < 2; i++) {
        if (want) subs[i] = sub(g_module, names[i], [](const char*, const char*, void*) {}, nullptr);
        else unsub(subs[i]), subs[i] = 0;
    }
}

void onKey(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUpNow) { g_run.key(static_cast<int>(vk), !isUpNow); }

void scriptMain() {
    g_run.dir = myFolder();
    if (auto sub = hookProc<decltype(::eventSubscribe)>("eventSubscribe"))
        sub(g_module, "*", [](const char* name, const char* json, void*) {
            if (g_run.host) g_run.host->event(name, json);
        }, nullptr);
    for (ULONGLONG next = 0;; WAIT(0)) {
        if (GetTickCount64() >= next) {
            next = GetTickCount64() + 1000;
            g_run.check(GetModuleHandleW(L"ViceMenu.asi") != nullptr);
        }
        g_run.frame();
        tickMissionEvents();
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
    }
    return TRUE;
}
