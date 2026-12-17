// The host for tests/loadertest.cpp: a program that imports xinput1_4.dll, as larp.exe does. loadertest.exe copies
// it beside the built loader and runs it there, so Windows binds the import to that copy. One pass/FAIL line per check;
// the exit code is the number that failed.
//   host.exe hook   mods\ViceHook.dll is beside it: the loader loads it and logs that
//   host.exe none   no ViceHook.dll: nothing is loaded and no log is written
#include <windows.h>
#include <tlhelp32.h>

#include <cstdio>
#include <fstream>
#include <string>

// Not from xinput.h: with dllimport, &XInputGetState is the function the import was bound to, not a stub in this exe.
extern "C" __declspec(dllimport) DWORD WINAPI XInputGetState(DWORD user, void* state);

namespace {
int g_failed;
void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}

// True once no thread of this process started in module m: the loader's one thread has returned. A thread it can't
// ask counts as the loader's, so a failure here times out instead of passing.
bool loaderThreadDone(HMODULE m) {
    using Query = LONG(WINAPI*)(HANDLE, int, void*, ULONG, ULONG*);
    static auto query = reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread"));
    auto base = reinterpret_cast<BYTE*>(m);
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (!query || snap == INVALID_HANDLE_VALUE) return false;
    bool done = true;
    THREADENTRY32 te{sizeof te};
    for (BOOL more = Thread32First(snap, &te); more && done; more = Thread32Next(snap, &te)) {
        if (te.th32OwnerProcessID != GetCurrentProcessId() || te.th32ThreadID == GetCurrentThreadId()) continue;
        HANDLE t = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID);
        BYTE* start = nullptr;
        // 9: ThreadQuerySetWin32StartAddress, the function given to CreateThread
        if (!t || query(t, 9, &start, sizeof start, nullptr) != 0) done = false;
        else if (start >= base && start < base + nt->OptionalHeader.SizeOfImage) done = false;
        if (t) CloseHandle(t);
    }
    CloseHandle(snap);
    return done;
}

// Polls until done() or 10 seconds have passed
template <class F>
bool within(F done) {
    for (ULONGLONG end = GetTickCount64() + 10000; !done(); Sleep(20))
        if (GetTickCount64() > end) return false;
    return true;
}

bool samePath(const std::wstring& a, const wchar_t* b) { return _wcsicmp(a.c_str(), b) == 0; }
}  // namespace

int wmain(int argc, wchar_t** argv) {
    const bool hook = argc > 1 && wcscmp(argv[1], L"hook") == 0;
    wchar_t exe[MAX_PATH], path[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir = exe;
    dir.resize(dir.find_last_of(L'\\'));

    HMODULE bound = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&XInputGetState), &bound);
    expect(bound && GetModuleFileNameW(bound, path, MAX_PATH) && samePath(dir + L"\\xinput1_4.dll", path),
           "the exe's xinput1_4.dll import is bound to the loader beside it");

    GetSystemDirectoryW(path, MAX_PATH);
    HMODULE sys = LoadLibraryExW((std::wstring(path) + L"\\xinput1_4.dll").c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    expect(sys && sys != bound, "the system's xinput1_4.dll is another module");
    if (!sys || !bound) return g_failed;
    auto sysGet = reinterpret_cast<DWORD(WINAPI*)(DWORD, void*)>(GetProcAddress(sys, "XInputGetState"));
    bool same = sysGet != nullptr;
    for (DWORD user = 0; user < 4 && same; user++) {
        DWORD a[4] = {}, b[4] = {};  // XINPUT_STATE
        same = XInputGetState(user, a) == sysGet(user, b);
    }
    expect(same, "XInputGetState through the loader returns what the system's returns, for pads 0 to 3");

    // With no pad plugged in pads 0 to 3 give 1167 from the system DLL and from the loader's fallback alike, so they
    // can't show that anything is passed on. A user index out of range does: the system gives 160 (bad arguments),
    // the fallback 1167.
    auto sysCaps = reinterpret_cast<DWORD(WINAPI*)(DWORD, DWORD, void*)>(GetProcAddress(sys, "XInputGetCapabilities"));
    auto loaderCaps = reinterpret_cast<DWORD(WINAPI*)(DWORD, DWORD, void*)>(GetProcAddress(bound, "XInputGetCapabilities"));
    DWORD a[4] = {}, b[4] = {}, c[16] = {};
    const DWORD sysState = sysGet ? sysGet(4, a) : 0;
    expect(sysState != ERROR_DEVICE_NOT_CONNECTED, "the system's XInputGetState tells pad 4 from a missing pad");
    expect(sysGet && XInputGetState(4, b) == sysState, "XInputGetState through the loader gives the system's answer for pad 4");
    const DWORD sysCapsOut = sysCaps ? sysCaps(4, 0, c) : 0;
    expect(sysCapsOut != ERROR_DEVICE_NOT_CONNECTED && loaderCaps && loaderCaps(4, 0, c) == sysCapsOut,
           "XInputGetCapabilities through the loader gives the system's answer for pad 4");

    // The system DLL's ordinals, checked against the system DLL itself, so a wrong table here fails too
    const struct { const char* name; WORD ordinal; } named[] = {
        {"XInputGetState", 2}, {"XInputSetState", 3}, {"XInputGetCapabilities", 4}, {"XInputEnable", 5},
        {"XInputGetBatteryInformation", 7}, {"XInputGetKeystroke", 8}, {"XInputGetAudioDeviceIds", 10}};
    for (auto& e : named) {
        char what[128];
        FARPROC s = GetProcAddress(sys, e.name), l = GetProcAddress(bound, e.name);
        snprintf(what, sizeof what, "the system's %s is ordinal %u", e.name, e.ordinal);
        expect(s && s == GetProcAddress(sys, MAKEINTRESOURCEA(e.ordinal)), what);
        snprintf(what, sizeof what, "the loader's %s is ordinal %u too", e.name, e.ordinal);
        expect(l && l == GetProcAddress(bound, MAKEINTRESOURCEA(e.ordinal)), what);
    }

    const std::wstring mods = dir + L"\\mods", log = mods + L"\\ViceHookLoader.log";
    if (hook) {
        expect(within([] { return GetModuleHandleW(L"ViceHook.dll") != nullptr; }), "ViceHook.dll is loaded");
        HMODULE vh = GetModuleHandleW(L"ViceHook.dll");
        expect(vh && GetModuleFileNameW(vh, path, MAX_PATH) && samePath(mods + L"\\ViceHook.dll", path),
               "from the mods folder beside the exe");
        expect(within([bound] { return loaderThreadDone(bound); }), "the loader's thread returns");
        std::string line;
        std::getline(std::ifstream(log.c_str()), line);
        expect(line.rfind("loaded ", 0) == 0 && line.find("\\mods\\ViceHook.dll into ") != std::string::npos,
               "ViceHookLoader.log says what it loaded");
    } else {
        expect(within([bound] { return loaderThreadDone(bound); }), "the loader's thread returns");
        expect(!GetModuleHandleW(L"ViceHook.dll"), "with no ViceHook.dll, nothing is loaded");
        expect(GetFileAttributesW(log.c_str()) == INVALID_FILE_ATTRIBUTES &&
                   GetFileAttributesW((dir + L"\\..\\mods\\ViceHookLoader.log").c_str()) == INVALID_FILE_ATTRIBUTES,
               "and no ViceHookLoader.log is written");
    }
    return g_failed;
}
