// A stand-in ViceHook.dll for modsdktest.exe (and, built as netvh.dll with STANDIN_NATIVES, for nettest.exe): the exports ViceModSdk.asi imports. Natives return 0 (no player), the
// wallet holds $500, and the calls the test checks write a line to ViceHook.log beside this DLL: logLine's lines,
// "text: " and each drawText, "toast: ", "pattern: ", "hook", "unhook", "money" and "weapon". Test hooks:
// modsdkRun runs the registered script up to its next scriptWait, modsdkKey presses a key, modsdkUnload runs the
// unload handler as a reload does.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"

#include <cstdio>
#include <string>

static std::wstring g_log;
static void (*g_main)();
static void (*g_unload)();
static KeyboardHandler g_keys;
static void *g_test, *g_script;

static void note(const std::string& line) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, g_log.c_str(), L"a") || !f) return;
    fprintf(f, "%s\n", line.c_str());
    fclose(f);
}

VH_API void scriptRegister(HMODULE, void (*main)()) { g_main = main; }
VH_API void scriptUnregister(HMODULE) {}
VH_API void scriptWait(DWORD) { SwitchToFiber(g_test); }
#ifdef STANDIN_NATIVES  // nettest: each native's id in the log
VH_API void nativeInit(uint64_t id) {
    char b[40];
    snprintf(b, sizeof(b), "native 0x%016llX", static_cast<unsigned long long>(id));
    note(b);
}
#else
VH_API void nativeInit(uint64_t) {}
#endif
VH_API void nativePush64(uint64_t) {}
VH_API uint64_t* nativeCall() {
    static uint64_t cells[16];
    return cells;
}
VH_API void keyboardHandlerRegister(KeyboardHandler handler) { g_keys = handler; }
VH_API void keyboardHandlerUnregister(KeyboardHandler) {}
VH_API void unloadHandlerRegister(HMODULE, void (*handler)()) { g_unload = handler; }
VH_API void blockGameKey(int) {}
VH_API void drawRect(float, float, float, float, uint32_t) {}
VH_API void drawText(const char* utf8, float, float, float, uint32_t, int) { note("text: " + std::string(utf8)); }
VH_API float getTextWidth(const char* utf8, float size) { return strlen(utf8) * size * 0.5f; }
VH_API void showNotification(const char* utf8) { note("toast: " + std::string(utf8)); }
VH_API void logLine(const char* utf8) { note(utf8); }
VH_API void* getGameImage(size_t* size) {
    if (size) *size = 0x1000;
    return reinterpret_cast<void*>(0x140000000ull);
}
VH_API void* patternFind(const char* pattern, int*) {
    note("pattern: " + std::string(pattern));
    return nullptr;
}
VH_API int hookInstall(HMODULE, void*, void*, void** original, const void*, int) {
    note("hook");
    *original = nullptr;
    return 7;
}
VH_API BOOL hookRemove(int id) {
    note("unhook " + std::to_string(id));
    return TRUE;
}
VH_API BOOL memRead(const void*, void*, size_t) { return FALSE; }
VH_API BOOL memWrite(void*, const void*, size_t) { return FALSE; }
VH_API int64_t moneyGet(int which) { return which == VH_MONEY_WALLET ? 500 : 0; }
VH_API BOOL moneyAdd(int which, int64_t amount) {
    note("money " + std::to_string(which) + " " + std::to_string(amount));
    return TRUE;
}
VH_API BOOL spawnVehicle(uint64_t key, Vector3, float, Vehicle* out) {
    char b[48];
    snprintf(b, sizeof(b), "spawnVehicle 0x%016llX", static_cast<unsigned long long>(key));
    note(b);
    out->a = 1, out->b = 2;
    return TRUE;
}
VH_API BOOL giveWeapon(Ped, uint32_t key) {
    note("weapon " + std::to_string(key));
    return TRUE;
}

static void WINAPI runScript(void*) {
    g_main();
    note("script returned");
    for (;;) SwitchToFiber(g_test);
}

extern "C" __declspec(dllexport) void modsdkRun() {
    if (!g_main) return;
    g_test = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(nullptr);
    if (!g_script) g_script = CreateFiber(0, runScript, nullptr);
    SwitchToFiber(g_script);
}
extern "C" __declspec(dllexport) void modsdkKey(DWORD vk) {
    if (!g_keys) return;
    g_keys(vk, 1, 0, FALSE, FALSE, FALSE, FALSE);
    g_keys(vk, 1, 0, FALSE, FALSE, TRUE, TRUE);
}
extern "C" __declspec(dllexport) void modsdkUnload() {
    if (g_unload) g_unload();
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
