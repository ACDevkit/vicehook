// ViceHook's conformance plugin: put ViceHookConformance.asi beside a ViceHook.dll (official, a fork, or another
// project's copy of the interface) and start the game. When the player is in the world it checks that every export in
// sdk/abi/exports.txt is there and that a set of them behave as docs/PLUGINS.md says, and writes the result to
// ViceHook-conformance.txt beside itself and to ViceHook.log. It changes nothing in the game. It binds every export by
// name, so it loads under any build, and a missing one is a FAIL line, not a load error.
#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "exports.inc"  // kExports: name and first release of each export, made from sdk/abi/exports.txt

namespace {
HMODULE g_self, g_host;
std::string g_out;
int g_pass, g_fail;

template <class F>
F* fn(const char* name) {
    return reinterpret_cast<F*>(GetProcAddress(g_host, name));
}
void line(const char* fmt, const char* a = "", const char* b = "") {
    char s[512];
    snprintf(s, sizeof(s), fmt, a, b);
    g_out += s;
    g_out += "\n";
}
void check(bool ok, const char* what) {
    line("%s %s", ok ? "PASS" : "FAIL", what);
    (ok ? g_pass : g_fail)++;
}

void run() {
    char build[128] = "?";
    if (auto b = fn<int(char*, int)>("getHookBuild")) b(build, sizeof(build));
    const uint32_t v = fn<uint32_t()>("getHookVersion") ? fn<uint32_t()>("getHookVersion")() : 0;
    char head[256];
    snprintf(head, sizeof(head), "ViceHook conformance: the host reports %u.%u.%u (%s)", v >> 16, (v >> 8) & 0xFF, v & 0xFF, build);
    line("%s", head);
    int present = 0, missing = 0;
    for (auto& e : kExports) {
        const bool have = GetProcAddress(g_host, e.name) != nullptr;
        present += have, missing += !have;
        if (!have) line("FAIL export %s (since %s) is missing", e.name, e.since), g_fail++;
    }
    char sum[128];
    snprintf(sum, sizeof(sum), "%d of %d exports present", present, present + missing);
    check(missing == 0, sum);
    // Behaviour, read-only.
    auto exists = fn<BOOL(uint64_t)>("nativeExists");
    check(exists && exists(0x6471F11FF69D8A77ull) && !exists(0x1111111111111111ull),
          "nativeExists: PLAYER_PED_ID is there, a made-up id is not");
    auto count = fn<int()>("getNativeCount");
    check(count && count() > 1000, "getNativeCount: over 1,000 natives bound");
    auto game = fn<uint32_t()>("getGameVersion");
    check(game && game() != 0, "getGameVersion: the game's PE timestamp");
    auto tex = fn<int(const char*)>("createTexture");
    check(tex && tex("no-such-file-for-conformance.png") == -1, "createTexture: -1 for a missing file");
    auto width = fn<float(const char*, float)>("getTextWidth");
    check(width && width("", 0.03f) == 0 && width("ViceHook", 0.03f) > 0, "getTextWidth: 0 for no text, more for some");
    auto plugins = fn<int()>("getPluginCount");
    check(plugins && plugins() >= 1, "getPluginCount: at least this plugin");
    auto keyText = fn<int(DWORD, char*, int)>("keyToText");
    char k[8] = {};
    check(keyText && keyText(VK_F1, k, sizeof(k)) == 0, "keyToText: F1 types nothing");
    auto inView = fn<BOOL()>("gameInView");
    check(inView != nullptr, "gameInView is callable");
    line("%s", g_fail ? "RESULT: FAIL" : "RESULT: PASS");
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_self, path, MAX_PATH);
    wcscpy_s(wcsrchr(path, L'\\') + 1, MAX_PATH - (wcsrchr(path, L'\\') + 1 - path), L"ViceHook-conformance.txt");
    if (FILE* f = _wfopen(path, L"wb")) fwrite(g_out.data(), 1, g_out.size(), f), fclose(f);
    if (auto log = fn<void(const char*)>("logLine")) {
        char s[160];
        snprintf(s, sizeof(s), "conformance: %d PASS, %d FAIL (ViceHook-conformance.txt)", g_pass, g_fail);
        log(s);
    }
}

void scriptMain() {
    auto wait = fn<void(DWORD)>("scriptWait");
    auto init = fn<void(uint64_t)>("nativeInit");
    auto call = fn<uint64_t*()>("nativeCall");
    auto exists = fn<BOOL(uint64_t)>("nativeExists");
    for (int i = 0; wait && init && call && exists && exists(0x6471F11FF69D8A77ull) && i < 600; i++) {  // the player, or a minute
        init(0x6471F11FF69D8A77ull);  // PLAYER_PED_ID
        const uint64_t* r = call();
        if (r && (r[0] || r[1])) break;
        wait(100);
    }
    run();
    for (;;) wait ? wait(1000) : Sleep(1000);
}
}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    g_self = module;
    g_host = GetModuleHandleW(L"ViceHook.dll");
    if (!g_host && GetProcAddress(GetModuleHandleW(nullptr), "scriptRegister")) g_host = GetModuleHandleW(nullptr);  // a test host
    auto reg = g_host ? fn<void(HMODULE, void (*)())>("scriptRegister") : nullptr;
    if (!reg) return TRUE;  // no ViceHook: nothing to check
    reg(module, scriptMain);
    return TRUE;
}
