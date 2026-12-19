// ViceModSdk.asi without the game: build/Release/modsdktest.exe
// Puts modsdkvh.dll (a stand-in, as ViceHook.dll), ViceModSdk.asi and, in gta6-mod-sdk\, the test mod, a mod that
// faults and a DLL that is no mod into %TEMP%\vh-modsdk, loads them, runs frames and presses the menu's keys, then
// checks ViceHook.log: what each mod was given and answered, the F5 panel, the faulting mod turned off, and a reload
// taking the hooks off before on_unload.
#include <windows.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {
int g_failed;
std::vector<std::string> g_log;

void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}
size_t find(const std::string& line, size_t from = 0) {
    for (size_t i = from; i < g_log.size(); i++)
        if (g_log[i] == line) return i;
    return std::string::npos;
}
bool has(const std::string& line) { return find(line) != std::string::npos; }
bool hasPrefix(const std::string& p) {
    for (auto& l : g_log)
        if (!l.compare(0, p.size(), p)) return true;
    return false;
}
}  // namespace

int main() {
    wchar_t exe[MAX_PATH], tmp[MAX_PATH];
    std::wstring here(exe, GetModuleFileNameW(nullptr, exe, MAX_PATH));
    here = here.substr(0, here.find_last_of(L'\\') + 1);
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring dir = std::wstring(tmp) + L"vh-modsdk", mods = dir + L"\\gta6-mod-sdk";
    CreateDirectoryW(dir.c_str(), nullptr);
    CreateDirectoryW(mods.c_str(), nullptr);
    DeleteFileW((dir + L"\\ViceHook.log").c_str());
    bool copied = CopyFileW((here + L"modsdkvh.dll").c_str(), (dir + L"\\ViceHook.dll").c_str(), FALSE) &&
                  CopyFileW((here + L"ViceModSdk.asi").c_str(), (dir + L"\\ViceModSdk.asi").c_str(), FALSE) &&
                  CopyFileW((here + L"modsdkmod.dll").c_str(), (mods + L"\\modsdkmod.dll").c_str(), FALSE) &&
                  CopyFileW((here + L"modsdkbad.dll").c_str(), (mods + L"\\modsdkbad.dll").c_str(), FALSE) &&
                  CopyFileW((here + L"modsdkvh.dll").c_str(), (mods + L"\\notamod.dll").c_str(), FALSE);
    expect(copied, "files copied");
    HMODULE vh = LoadLibraryW((dir + L"\\ViceHook.dll").c_str());
    HMODULE asi = vh ? LoadLibraryW((dir + L"\\ViceModSdk.asi").c_str()) : nullptr;
    expect(asi != nullptr, "ViceModSdk.asi loads beside ViceHook.dll");
    if (!asi) return 1;
    auto run = reinterpret_cast<void (*)()>(GetProcAddress(vh, "modsdkRun"));
    auto key = reinterpret_cast<void (*)(DWORD)>(GetProcAddress(vh, "modsdkKey"));
    auto unload = reinterpret_cast<void (*)()>(GetProcAddress(vh, "modsdkUnload"));
    run(), run(), run();
    key(VK_F5), run();
    key(VK_RETURN), run();
    key(VK_DOWN), run();
    key(VK_RETURN), run();
    key(VK_DOWN), run();
    key(VK_RIGHT), run();
    unload();

    std::ifstream in((dir + L"\\ViceHook.log").c_str());
    for (std::string l; std::getline(in, l);) g_log.push_back(l);
    for (auto& l : g_log) printf("  | %s\n", l.c_str());
    const std::string t = "[gta6-mod-sdk] Test Mod: ";
    expect(has(t + "on_load abi 1 game 1 menu 1"), "the mod gets the host, the game API and the menu API");
    expect(hasPrefix("[gta6-mod-sdk] Test Mod 1.0 (modsdkmod.dll): loaded"), "the mod is named in the log as loaded");
    expect(has("pattern: 48 8B ? 05") && has(t + "scan 0"), "scan_title asks patternFind with the mask's wildcards");
    expect(has("hook") && has(t + "hook 1"), "install_hook goes to hookInstall");
    expect(has(t + "time 0") && has(t + "bad time 6"), "set_world_time: OK, and 25:00 refused");
    expect(has(t + "vehicles 0"), "vehicles are not available");
    expect(has("toast: Test Mod is on"), "notify shows a notification");
    expect(hasPrefix(t + "frame 1 ") && !has(t + "frame 1 0 0"), "on_frame gets the frame with a window size");
    expect(has("text: mod text"), "the frame's draw_text draws");
    expect(has("text: gta6-mod-sdk mods (ViceHook)") && has("text: God mode") && has("text: OFF") &&
               has("text: Cash +100") && has("text: Info line"),
           "F5 opens the panel: title, info line, rows and a row's value");
    expect(has(t + "god 4"), "Enter runs the selected row (god mode: no player in the stand-in)");
    expect(has("money 0 100") && has(t + "cash 0 500 600"), "Down and Enter: add_cash pays into the wallet");
    expect(has(t + "adjust 1 0"), "Right adjusts the selected row");
    expect(hasPrefix("[gta6-mod-sdk] Bad Mod: its on_frame faulted (0xC0000005): turned off"), "a faulting mod is turned off");
    expect(hasPrefix("[gta6-mod-sdk] notamod.dll: no victory_mod_query: not loaded"), "a DLL that is no mod is left out");
    const size_t unhook = find("unhook 7"), bye = find(t + "on_unload");
    expect(unhook != std::string::npos && bye != std::string::npos && unhook < bye, "a reload takes the hooks off, then on_unload");
    expect(!has("[gta6-mod-sdk] Bad Mod: on_unload"), "a mod turned off gets no on_unload");
    printf("%s: %d failed\n", g_failed ? "FAIL" : "PASS", g_failed);
    return g_failed ? 1 : 0;
}
