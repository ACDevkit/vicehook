// A VISE plugin's own second DLL, which the plugin loads itself (as Modmee's modmee.asi loads modmee_core.dll) and
// which looks for vise-menu.asi: visetest checks the host's lookup reaches it too.
#include <windows.h>
#include <psapi.h>

#include <cwchar>

extern "C" __declspec(dllexport) int stub_core_finds_menu() {
    HMODULE m = GetModuleHandleA("vise-menu.asi");
    return m && GetProcAddress(m, "vise_menu_get_ext_v1") ? 1 : 0;
}

// As Modmee's core finds it: every loaded module's file name, the one called vise-menu.asi
extern "C" __declspec(dllexport) int stub_core_walk_finds_menu() {
    HMODULE mods[512];
    DWORD need = 0;
    if (!K32EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &need)) return 0;
    for (DWORD i = 0; i < need / sizeof(HMODULE) && i < 512; i++) {
        wchar_t path[MAX_PATH];
        const DWORD n = GetModuleFileNameW(mods[i], path, MAX_PATH);
        const wchar_t* name = n ? wcsrchr(path, L'\\') : nullptr;
        if (name && !_wcsicmp(name + 1, L"vise-menu.asi")) return GetProcAddress(mods[i], "vise_menu_get_ext_v1") ? 1 : 0;
    }
    return 0;
}
