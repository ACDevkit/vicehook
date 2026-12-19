// ViceLuau.asi: VISE's .luau scripts from scripts\ beside it, run by our own Luau host (lua/luauhost.cpp) through
// ViceHook. Loads them at the first tick, reloads one when its file changes. docs/luau.md.
#include <windows.h>

#include "../menu/hookgame.h"
#include "luauhost.h"

namespace {

HMODULE g_module;
HookGame g_game("ViceLuau");
lu::Host g_host(g_game);

std::wstring myFolder() {
    wchar_t p[MAX_PATH];
    const std::wstring s(p, GetModuleFileNameW(g_module, p, MAX_PATH));
    return s.substr(0, s.find_last_of(L"\\/") + 1);
}

void onKey(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUpNow) { g_host.key(static_cast<int>(vk), !isUpNow); }

void scriptMain() {
    if (auto sub = hookProc<decltype(::eventSubscribe)>("eventSubscribe"))
        sub(g_module, "*", [](const char* name, const char* json, void*) { g_host.event(name, json); }, nullptr);
    g_host.loadAll(myFolder() + L"scripts");
    for (;; WAIT(0)) g_host.frame();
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
