// A stand-in plugin for reloadtest: reports the path Windows gives it for itself, and counts its ViceHookOnLoad calls.
#include <windows.h>

static HMODULE g_self;

extern "C" __declspec(dllexport) DWORD pluginPathW(wchar_t* buf, DWORD n) { return GetModuleFileNameW(g_self, buf, n); }
extern "C" __declspec(dllexport) DWORD pluginPathA(char* buf, DWORD n) { return GetModuleFileNameA(g_self, buf, n); }

// For unloadHandlerRegister: VH_TEST_DETACH then says whether this ran before DLL_PROCESS_DETACH.
static bool g_unloadRan;
extern "C" __declspec(dllexport) void onUnload() { g_unloadRan = true; }

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) g_self = module;
    if (reason == DLL_PROCESS_DETACH) SetEnvironmentVariableA("VH_TEST_DETACH", g_unloadRan ? "after onUnload" : "no onUnload");
    return TRUE;
}

// Each load is a fresh copy, so onLoadCalls counts that load's calls. With VH_TEST_ONLOAD_FAULT set it faults.
static int g_onLoads;
extern "C" __declspec(dllexport) void ViceHookOnLoad() {
    g_onLoads++;
    if (GetEnvironmentVariableA("VH_TEST_ONLOAD_FAULT", nullptr, 0)) {
        int* volatile nowhere = nullptr;
        *nowhere = 1;
    }
}
extern "C" __declspec(dllexport) int onLoadCalls() { return g_onLoads; }
