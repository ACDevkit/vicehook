// A plugin for ViceMenu's in-game self-test (part "lua2"), built three times (CMakeLists.txt), one define each:
//   vh-slow.asi   its script takes 8 ms every tick: ViceHook names it as slow (getPluginTime, ViceHook.log)
//   vh-fault.asi  its three handlers of the event "gameplug.fault" fault: after three, ViceHook switches it off
//   vh-crash.asi  the event "gameplug.crash" makes it crash on a thread of its own, outside every guard: the game
//                 dies and ViceHook-crash.txt names this plugin
// Built with the repo (CMakeLists.txt), never shipped.
#include <windows.h>

#include "../sdk/inc/main.h"

namespace {

void onFault(const char*, const char*, void*) {
    volatile int* p = nullptr;
    *p = 1;  // ViceHook catches it in the handler and counts it
}

DWORD WINAPI crashThread(void*) {
    volatile int* p = nullptr;
    *p = 2;  // no guard on this thread: the game dies here
    return 0;
}
void onCrash(const char*, const char*, void*) {
    if (HANDLE t = CreateThread(nullptr, 0, crashThread, nullptr, 0, nullptr)) CloseHandle(t);
}

void scriptMain() {
    for (;;) {
#ifdef GAMEPLUG_SLOW
        Sleep(8);
#endif
        scriptWait(0);
    }
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        scriptRegister(module, scriptMain);
#ifdef GAMEPLUG_FAULT
        for (int i = 0; i < 3; i++) eventSubscribe(module, "gameplug.fault", onFault, nullptr);  // a faulting handler goes: three
#endif
#ifdef GAMEPLUG_CRASH
        eventSubscribe(module, "gameplug.crash", onCrash, nullptr);
#endif
    } else if (reason == DLL_PROCESS_DETACH) {
        scriptUnregister(module);
    }
    return TRUE;
}
