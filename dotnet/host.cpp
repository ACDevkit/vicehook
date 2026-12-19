// ViceHook.NET.asi: C# scripts on .NET 8. It starts the .NET runtime (hostfxr, from the installed .NET 8) with
// dotnet\ViceHook.NET.dll beside it, which compiles dotnet\scripts\*.cs and runs their Tick every frame.
// .NET code never runs on ViceHook's script fiber: it runs on a thread of this plugin's own. Each frame the script
// fiber lets that thread run one tick and waits for it; a native call or a spawn the tick makes is handed back to the
// fiber, run there, and its result handed over. A tick that takes over 5 s stops the scripts (the game goes on).
#include <windows.h>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <string>

#include "../sdk/inc/main.h"
#include <coreclr_delegates.h>
#include <hostfxr.h>
#include <nethost.h>

namespace {

HMODULE g_module;

void logf(const char* fmt, ...) {
    char b[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof(b), fmt, a);
    va_end(a);
    logLine(b);
}

// The mods folder (ViceHook.dll's), where dotnet\ is: not the shadow copy ViceHook may load this plugin from.
std::wstring myFolder() {
    wchar_t p[MAX_PATH];
    const std::wstring s(p, GetModuleFileNameW(GetModuleHandleW(L"ViceHook.dll"), p, MAX_PATH));
    return s.substr(0, s.find_last_of(L"\\/") + 1);
}

// ---- the table the managed side calls (ViceHook.NET.dll's HostApi has the same layout) -----------------------------
struct HostApi {
    uint32_t size;
    int(__cdecl* native)(uint64_t hash, const uint64_t* args, int argc, uint64_t* ret);  // ret: 2 cells
    void(__cdecl* log)(const char* utf8);
    void(__cdecl* notify)(const char* utf8);
    int(__cdecl* spawnVehicle)(uint64_t key, float x, float y, float z, float heading, uint64_t* out);  // out: 2 cells
    int(__cdecl* keyDown)(int vk);
    int(__cdecl* keyPressed)(int vk);
};

// One request at a time from the .NET thread to the script fiber, while a tick runs.
HANDLE g_tickGo, g_tickDone, g_ask, g_answered;
void (*g_job)(void*);
void* g_jobArg;
std::atomic<bool> g_inTick, g_stalled;
DWORD g_netThread;

bool onFiber(void (*job)(void*), void* arg) {
    if (!g_inTick || GetCurrentThreadId() != g_netThread) return false;  // natives only from a script's Tick
    g_job = job, g_jobArg = arg;
    SignalObjectAndWait(g_ask, g_answered, INFINITE, FALSE);
    return true;
}

struct NativeJob {
    uint64_t hash;
    const uint64_t* args;
    int argc;
    uint64_t* ret;
    bool ok;
};
void runNative(void* p) {
    auto* j = static_cast<NativeJob*>(p);
    nativeInit(j->hash);
    for (int i = 0; i < j->argc; i++) nativePush64(j->args[i]);
    const uint64_t* r = nativeCall();
    j->ret[0] = r[0], j->ret[1] = r[1];
    j->ok = true;
}
int __cdecl apiNative(uint64_t hash, const uint64_t* args, int argc, uint64_t* ret) {
    if (argc < 0 || argc > 32 || (argc && !args) || !ret) return 0;
    NativeJob j{hash, args, argc, ret, false};
    return onFiber(runNative, &j) && j.ok;
}
void __cdecl apiLog(const char* s) {
    if (s) logf("ViceHook.NET: %s", s);
}
void __cdecl apiNotify(const char* s) {
    if (s) showNotification(s);
}
struct SpawnJob {
    uint64_t key;
    Vector3 at;
    float heading;
    Vehicle out;
    BOOL ok;
};
void runSpawn(void* p) {
    auto* j = static_cast<SpawnJob*>(p);
    j->ok = spawnVehicle(j->key, j->at, j->heading, &j->out);
}
int __cdecl apiSpawnVehicle(uint64_t key, float x, float y, float z, float heading, uint64_t* out) {
    if (!out) return 0;
    SpawnJob j{key, {}, heading, {}, FALSE};
    j.at.x = x, j.at.y = y, j.at.z = z;
    if (!onFiber(runSpawn, &j) || !j.ok) return 0;
    out[0] = j.out.a, out[1] = j.out.b;
    return 1;
}
volatile bool g_down[256], g_pressed[256];
void onKey(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL up) {
    if (vk > 255) return;
    if (!up && !wasDown) g_pressed[vk] = true;
    g_down[vk] = !up;
}
int __cdecl apiKeyDown(int vk) { return vk >= 0 && vk < 256 && g_down[vk]; }
int __cdecl apiKeyPressed(int vk) { return vk >= 0 && vk < 256 && g_pressed[vk]; }

const HostApi kApi = {sizeof(HostApi), apiNative, apiLog, apiNotify, apiSpawnVehicle, apiKeyDown, apiKeyPressed};

// ---- the .NET thread ----------------------------------------------------------------------------------------------
using StartFn = int(CORECLR_DELEGATE_CALLTYPE*)(const HostApi* api, const wchar_t* folder);
using VoidFn = void(CORECLR_DELEGATE_CALLTYPE*)();
VoidFn g_tick, g_stop;
std::atomic<bool> g_ready, g_quit;
HANDLE g_thread;

bool startDotnet() {
    const std::wstring dir = myFolder() + L"dotnet\\";
    char_t fxr[MAX_PATH];
    size_t n = MAX_PATH;
    if (get_hostfxr_path(fxr, &n, nullptr) != 0) {
        logLine("ViceHook.NET: no .NET found: install the .NET 8 runtime (x64) from microsoft.com/net");
        return false;
    }
    HMODULE lib = LoadLibraryW(fxr);
    auto init = lib ? reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(
                          GetProcAddress(lib, "hostfxr_initialize_for_runtime_config")) : nullptr;
    auto get = lib ? reinterpret_cast<hostfxr_get_runtime_delegate_fn>(GetProcAddress(lib, "hostfxr_get_runtime_delegate")) : nullptr;
    auto close = lib ? reinterpret_cast<hostfxr_close_fn>(GetProcAddress(lib, "hostfxr_close")) : nullptr;
    if (!init || !get || !close) return logLine("ViceHook.NET: hostfxr has no hosting functions"), false;
    hostfxr_handle h = nullptr;
    // 1 and 2 (already started, with the same or other properties) are fine: a reload of the plugins.
    const int rc = init((dir + L"ViceHook.NET.runtimeconfig.json").c_str(), nullptr, &h);
    if (rc < 0 || !h) {
        logf("ViceHook.NET: .NET did not start (0x%08X): it needs the .NET 8 runtime (x64) and dotnet\\ViceHook.NET.runtimeconfig.json", rc);
        if (h) close(h);
        return false;
    }
    load_assembly_and_get_function_pointer_fn load = nullptr;
    get(h, hdt_load_assembly_and_get_function_pointer, reinterpret_cast<void**>(&load));
    close(h);
    if (!load) return logLine("ViceHook.NET: no assembly loader from .NET"), false;
    const std::wstring dll = dir + L"ViceHook.NET.dll";
    StartFn start = nullptr;
    auto entry = [&](const wchar_t* name, void** out) {
        return load(dll.c_str(), L"ViceHook.Host, ViceHook.NET", name, UNMANAGEDCALLERSONLY_METHOD, nullptr, out) == 0;
    };
    if (!entry(L"Start", reinterpret_cast<void**>(&start)) || !entry(L"Tick", reinterpret_cast<void**>(&g_tick)) ||
        !entry(L"Stop", reinterpret_cast<void**>(&g_stop)))
        return logf("ViceHook.NET: %ls has no ViceHook.Host entry points", dll.c_str()), false;
    return start(&kApi, dir.c_str()) != 0;
}

DWORD WINAPI netMain(void*) {
    g_netThread = GetCurrentThreadId();
    if (!startDotnet()) return 0;
    g_ready = true;
    for (;;) {
        WaitForSingleObject(g_tickGo, INFINITE);
        if (g_quit) break;
        g_inTick = true;
        g_tick();
        g_inTick = false;
        SetEvent(g_tickDone);
    }
    g_stop();
    return 0;
}

// ---- the script fiber ---------------------------------------------------------------------------------------------
void scriptMain() {
    g_thread = CreateThread(nullptr, 0, netMain, nullptr, 0, nullptr);
    for (;; WAIT(0)) {
        if (!g_ready || g_stalled) continue;
        SetEvent(g_tickGo);
        const HANDLE both[] = {g_tickDone, g_ask};
        for (const ULONGLONG until = GetTickCount64() + 5000;;) {
            const ULONGLONG now = GetTickCount64();
            const DWORD r = WaitForMultipleObjects(2, both, FALSE, now < until ? static_cast<DWORD>(until - now) : 0);
            if (r == WAIT_OBJECT_0) break;
            if (r == WAIT_OBJECT_0 + 1) {
                g_job(g_jobArg);
                SetEvent(g_answered);
                continue;
            }
            logLine("ViceHook.NET: a script's Tick took over 5 s: the C# scripts are stopped until the plugins reload");
            g_stalled = true;
            break;
        }
        for (auto& p : g_pressed) p = false;
    }
}

// Before ViceHook unloads this plugin: the scripts stop on the .NET thread, which then ends. .NET itself stays loaded
// (it can't be unloaded), and the next load starts the scripts again in it.
void onUnload() {
    if (!g_thread) return;
    g_quit = true;
    if (!g_stalled) {
        SetEvent(g_tickGo);
        if (WaitForSingleObject(g_thread, 5000) != WAIT_OBJECT_0) logLine("ViceHook.NET: the scripts did not stop in 5 s");
    }
    CloseHandle(g_thread);
    g_thread = nullptr;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        g_tickGo = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        g_tickDone = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        g_ask = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        g_answered = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
        unloadHandlerRegister(module, onUnload);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
    }
    return TRUE;
}
