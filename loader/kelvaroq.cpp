// ViceHook's adapter for the Kelvaroq launcher (loader/LOADER.md). Kelvaroq maps the game itself and loads a "script
// hook" DLL only through one export, kelvaroq_on_title_mapped, which it calls once on its start-up thread before the
// game's first code, with where the game is mapped. Built as ViceHookKelvaroq.dll and added on Kelvaroq's Mods page as
// a script hook, from the folder that holds ViceHook.dll and the plugins. It loads that ViceHook.dll and tells it where
// the game is (gameImageSet), then returns: ViceHook starts on a thread of its own, as under the other layers.
// One line to ViceHookKelvaroq.log beside it. Not 0 back means Kelvaroq logs "refused: ... returned <n>":
//   1 the launcher's structure is not version 1 of 32 bytes or more   2 no ViceHook.dll beside this DLL
//   3 ViceHook.dll would not load   4 that ViceHook is too old (no gameImageSet)   5 ViceHook refused the image
#include <windows.h>
#include <share.h>

#include <cstdint>
#include <cstdio>
#include <string>

namespace {

HMODULE g_self;

// The structure Kelvaroq passes (its docs, version 1); only these fields are read, after the size and version
struct TitleInfo {
    uint32_t structSize;
    uint32_t version;
    void* imageBase;
    uint64_t imageSize;
    const wchar_t* exePath;
};

std::wstring here() {
    wchar_t self[MAX_PATH];
    const DWORD n = GetModuleFileNameW(g_self, self, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return L"";
    std::wstring s = self;
    return s.substr(0, s.find_last_of(L"\\/"));
}

int32_t done(const std::wstring& dir, int32_t code, const wchar_t* what, unsigned long extra = 0) {
    if (FILE* f = _wfsopen((dir + L"\\ViceHookKelvaroq.log").c_str(), L"w", _SH_DENYNO)) {
        fwprintf(f, L"%ls (%lu)\n", what, extra);
        fclose(f);
    }
    return code;
}

}  // namespace

extern "C" __declspec(dllexport) int32_t kelvaroq_on_title_mapped(const TitleInfo* info) {
    const std::wstring dir = here();
    if (!info || info->version != 1 || info->structSize < sizeof(TitleInfo))
        return done(dir, 1, L"the launcher's title structure is not version 1 of 32 bytes or more");
    const std::wstring dll = dir + L"\\ViceHook.dll";
    if (GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES)
        return done(dir, 2, L"no ViceHook.dll beside ViceHookKelvaroq.dll");
    HMODULE vh = LoadLibraryExW(dll.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!vh) return done(dir, 3, L"ViceHook.dll would not load: Windows error", GetLastError());
    auto set = reinterpret_cast<BOOL (*)(void*, uint64_t)>(GetProcAddress(vh, "gameImageSet"));
    if (!set) return done(dir, 4, L"this ViceHook.dll is older than gameImageSet: update ViceHook");
    if (!set(info->imageBase, info->imageSize))
        return done(dir, 5, L"ViceHook refused the game image (ViceHook.log says why)");
    return done(dir, 0, L"loaded ViceHook.dll and gave it the game image");
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void*) {
    if (reason == DLL_PROCESS_ATTACH) g_self = inst, DisableThreadLibraryCalls(inst);
    return TRUE;
}
