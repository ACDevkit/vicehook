// ViceHook's loader, for a layer with no mods loader of its own (GIMZZY's larp build; loader/LOADER.md).
//
// Built as xinput1_4.dll and placed beside the layer's program (larp: bin\, beside larp.exe). The program
// imports xinput1_4.dll and Windows looks in the program's folder first, so this copy is loaded instead of
// the system's. It does two things:
//   1. hands the XInput functions programs use, by name or by ordinal, to the system's xinput1_4.dll, unchanged:
//      the seven named ones and ordinals 100-104 and 108. The system's ordinals 1 and 109 are not exported here;
//   2. loads ViceHook.dll from the mods folder beside the program's folder (larp's package folder) when one is
//      there, else from the mods folder beside the program; under vodka.exe only from the one beside vodka.exe.
//      ViceHook finds the game and loads the .asi plugins beside it, as under VIctory. Without a ViceHook.dll
//      there it only passes XInput through.
// It writes one line to ViceHookLoader.log in that mods folder. Taking the file away undoes it.
#include <windows.h>
#include <share.h>

#include <cstdio>
#include <string>

namespace {

HMODULE g_self;

// The system's exports, by the ordinal or name they are asked for (the same as the system DLL's).
enum Fn { kEnable, kAudioIds, kBattery, kCaps, kKeystroke, kState, kSetState,
          kStateEx, kWaitGuide, kCancelGuide, kPowerOff, kBaseBus, kCapsEx, kCount };
const char* const kNames[kCount] = {"XInputEnable", "XInputGetAudioDeviceIds", "XInputGetBatteryInformation",
                                    "XInputGetCapabilities", "XInputGetKeystroke", "XInputGetState", "XInputSetState",
                                    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr};
const WORD kOrdinals[kCount] = {0, 0, 0, 0, 0, 0, 0, 100, 101, 102, 103, 104, 108};
FARPROC g_fn[kCount];
INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;

BOOL CALLBACK resolve(PINIT_ONCE, void*, void**) {
    wchar_t path[MAX_PATH];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    if (n == 0 || n > MAX_PATH - 16) return TRUE;
    wcscat_s(path, L"\\xinput1_4.dll");
    // By its full path: the system's copy, not this one (which already holds the name xinput1_4.dll).
    HMODULE real = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!real || real == g_self) return TRUE;
    for (int i = 0; i < kCount; i++)
        g_fn[i] = GetProcAddress(real, kNames[i] ? kNames[i] : MAKEINTRESOURCEA(kOrdinals[i]));
    return TRUE;
}

template <class F>
F real(Fn i) {
    InitOnceExecuteOnce(&g_once, resolve, nullptr, nullptr);
    return reinterpret_cast<F>(g_fn[i]);
}

#include "loadvh.h"

}  // namespace

// The exports (the .def file gives them the system DLL's names and ordinals). Without the system DLL each
// answers as XInput does with no controller.
extern "C" {
void WINAPI vhXInputEnable(BOOL enable) {
    if (auto f = real<void(WINAPI*)(BOOL)>(kEnable)) f(enable);
}
DWORD WINAPI vhXInputGetAudioDeviceIds(DWORD user, LPWSTR render, UINT* renderCount, LPWSTR capture, UINT* captureCount) {
    auto f = real<DWORD(WINAPI*)(DWORD, LPWSTR, UINT*, LPWSTR, UINT*)>(kAudioIds);
    return f ? f(user, render, renderCount, capture, captureCount) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputGetBatteryInformation(DWORD user, BYTE type, void* info) {
    auto f = real<DWORD(WINAPI*)(DWORD, BYTE, void*)>(kBattery);
    return f ? f(user, type, info) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputGetCapabilities(DWORD user, DWORD flags, void* caps) {
    auto f = real<DWORD(WINAPI*)(DWORD, DWORD, void*)>(kCaps);
    return f ? f(user, flags, caps) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputGetKeystroke(DWORD user, DWORD reserved, void* keystroke) {
    auto f = real<DWORD(WINAPI*)(DWORD, DWORD, void*)>(kKeystroke);
    return f ? f(user, reserved, keystroke) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputGetState(DWORD user, void* state) {
    auto f = real<DWORD(WINAPI*)(DWORD, void*)>(kState);
    return f ? f(user, state) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputSetState(DWORD user, void* vibration) {
    auto f = real<DWORD(WINAPI*)(DWORD, void*)>(kSetState);
    return f ? f(user, vibration) : ERROR_DEVICE_NOT_CONNECTED;
}
// The unnamed ones (ordinals 100-104, 108), which SDL and others ask for by number.
DWORD WINAPI vhXInputGetStateEx(DWORD user, void* state) {
    auto f = real<DWORD(WINAPI*)(DWORD, void*)>(kStateEx);
    return f ? f(user, state) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputWaitForGuideButton(DWORD user, DWORD flags, void* listen) {
    auto f = real<DWORD(WINAPI*)(DWORD, DWORD, void*)>(kWaitGuide);
    return f ? f(user, flags, listen) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputCancelGuideButtonWait(DWORD user) {
    auto f = real<DWORD(WINAPI*)(DWORD)>(kCancelGuide);
    return f ? f(user) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputPowerOffController(DWORD user) {
    auto f = real<DWORD(WINAPI*)(DWORD)>(kPowerOff);
    return f ? f(user) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputGetBaseBusInformation(DWORD user, void* info) {
    auto f = real<DWORD(WINAPI*)(DWORD, void*)>(kBaseBus);
    return f ? f(user, info) : ERROR_DEVICE_NOT_CONNECTED;
}
DWORD WINAPI vhXInputGetCapabilitiesEx(DWORD one, DWORD user, DWORD flags, void* caps) {
    auto f = real<DWORD(WINAPI*)(DWORD, DWORD, DWORD, void*)>(kCapsEx);
    return f ? f(one, user, flags, caps) : ERROR_DEVICE_NOT_CONNECTED;
}
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void*) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    g_self = inst;
    DisableThreadLibraryCalls(inst);
    // Not from DllMain itself (the loader lock is held): the thread runs once this DLL is loaded.
    if (HANDLE t = CreateThread(nullptr, 0, loadViceHook, nullptr, 0, nullptr)) CloseHandle(t);
    return TRUE;
}
