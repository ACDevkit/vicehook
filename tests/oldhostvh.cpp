// A stand-in for ViceHook 0.2.0's ViceHook.dll, for oldhost.exe: its 19 exports, doing nothing, except that logLine,
// showNotification ("toast: " and the text) and the (un)registrations write a line to ViceHook.log beside this DLL for
// the test to read. Plus two test hooks: oldhostRun runs the registered script up to its next scriptWait, as ViceHook
// does, and oldhostKey presses a key. Built a second time as oldhostvh_nolog.dll, without logLine: a DLL named
// ViceHook.dll that isn't ViceHook at all.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"

#include <cstdio>
#include <string>

static std::wstring g_log;
static void (*g_main)();
static KeyboardHandler g_keys;
static void *g_test, *g_script;  // the fibers: oldhostRun's caller, and the script's

static void note(const char* line) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, g_log.c_str(), L"a") || !f) return;
    fprintf(f, "%s\n", line);
    fclose(f);
}

VH_API void scriptRegister(HMODULE, void (*main)()) {
    g_main = main;
    note("scriptRegister");
}
VH_API void scriptUnregister(HMODULE) { note("scriptUnregister"); }
VH_API void scriptWait(DWORD) { SwitchToFiber(g_test); }
VH_API void nativeInit(uint64_t) {}
VH_API void nativePush64(uint64_t) {}
VH_API uint64_t* nativeCall() {  // every native returns 0, as the real one never returns null
    static uint64_t cells[16];
    return cells;
}
VH_API BOOL nativeExists(uint64_t) { return FALSE; }
VH_API void keyboardHandlerRegister(KeyboardHandler handler) {
    g_keys = handler;
    note("keyboardHandlerRegister");
}
VH_API void keyboardHandlerUnregister(KeyboardHandler) { note("keyboardHandlerUnregister"); }
VH_API void blockGameInput(uint32_t) {}
VH_API void drawRect(float, float, float, float, uint32_t) {}
VH_API void drawText(const char*, float, float, float, uint32_t, int) {}
VH_API int createTexture(const char*) { return 0; }
VH_API void drawImage(int, float, float, float, float, float) {}
VH_API void showNotification(const char* utf8) { note(("toast: " + std::string(utf8)).c_str()); }
VH_API uint32_t getGameVersion() { return 0; }
VH_API uint32_t getHookVersion() { return 0x000200; }
#ifndef OLDHOST_NO_LOGLINE
VH_API void logLine(const char* utf8) { note(utf8); }
#endif
VH_API void* getGameBase() { return nullptr; }

// A script must not return (main.h). If one does, its fiber gives control back instead of ending the test's thread.
static void WINAPI runScript(void*) {
    g_main();
    note("script returned");
    for (;;) SwitchToFiber(g_test);
}

// The test hooks, which ViceHook doesn't have. Both do nothing until ViceMenu has registered.
extern "C" __declspec(dllexport) void oldhostRun() {
    if (!g_main) return;
    g_test = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(nullptr);
    if (!g_script) g_script = CreateFiber(0, runScript, nullptr);
    SwitchToFiber(g_script);
}
extern "C" __declspec(dllexport) void oldhostKey(DWORD vk) {
    if (!g_keys) return;
    g_keys(vk, 1, 0, FALSE, FALSE, FALSE, FALSE);  // down
    g_keys(vk, 1, 0, FALSE, FALSE, TRUE, TRUE);    // up
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        wchar_t path[MAX_PATH];
        GetModuleFileNameW(module, path, MAX_PATH);
        g_log = path;
        g_log.replace(g_log.find_last_of(L'\\') + 1, std::wstring::npos, L"ViceHook.log");
    }
    return TRUE;
}
