// Plugins built against old releases' SDKs, on the ViceHook.dll built here, without the game:
//   build/Release/oldpluginhost.exe
// Copies ViceHook.dll, oldplugin_0_1_0.asi and oldplugin_0_6_0.asi (tests/oldplugin.cpp against tests/oldsdk/<version>)
// to %TEMP%\vh-oldplugin, loads ViceHook.dll, then each plugin: it loads only when every export its release had is
// still there, and its call through the old declarations returns this build's version.
#include <windows.h>

#include <cstdio>
#include <string>

namespace {
int g_failed;
void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}
}  // namespace

int main() {
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring from = self;
    from = from.substr(0, from.find_last_of(L'\\') + 1);
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring dir = std::wstring(tmp) + L"vh-oldplugin\\";
    CreateDirectoryW(dir.c_str(), nullptr);
    for (const wchar_t* f : {L"ViceHook.dll", L"oldplugin_0_1_0.asi", L"oldplugin_0_6_0.asi"})
        expect(CopyFileW((from + f).c_str(), (dir + f).c_str(), FALSE), "copied in");

    HMODULE vh = LoadLibraryW((dir + L"ViceHook.dll").c_str());
    expect(vh != nullptr, "ViceHook.dll loads");
    auto version = vh ? reinterpret_cast<uint32_t (*)()>(GetProcAddress(vh, "getHookVersion")) : nullptr;
    struct Old { const char* version; const wchar_t* file; };
    for (Old o : {Old{"0.1.0", L"oldplugin_0_1_0.asi"}, Old{"0.6.0", L"oldplugin_0_6_0.asi"}}) {
        const char* v = o.version;
        HMODULE p = LoadLibraryExW((dir + o.file).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        char what[160];
        snprintf(what, sizeof(what), "a plugin built against %s's SDK loads: every export it imports is there (error %lu)",
                 v, p ? 0 : GetLastError());
        expect(p != nullptr, what);
        auto check = p ? reinterpret_cast<uint32_t (*)()>(GetProcAddress(p, "oldCheck")) : nullptr;
        snprintf(what, sizeof(what), "its calls through %s's declarations answer: getHookVersion %06x", v,
                 check ? check() : 0u);
        expect(check && version && check() == version(), what);
    }
    printf(g_failed ? "FAIL\n" : "PASS\n");
    return g_failed ? 1 : 0;
}
