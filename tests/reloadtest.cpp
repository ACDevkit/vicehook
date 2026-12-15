// Offline check of plugin loading and hot reload, no game: loads testplugin.asi
// from a copy, checks the path it sees for itself, overwrites the original
// while it is loaded, reloads.
//   reloadtest.exe <testplugin.asi>
#include "../src/core.cpp"

namespace {
int g_failed;
void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}
void dummyKeys(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL) {}
// Unload handlers: what the first saw, in "order" each one's letter.
HMODULE g_unloadModule;
bool g_unloadWaited;
std::string g_unloadOrder;
void unloadA() {
    g_unloadModule = g_current ? g_current->module : nullptr;
    ULONGLONG t = GetTickCount64();
    scriptWait(2000);
    g_unloadWaited = GetTickCount64() - t >= 1000;
    g_unloadOrder += "A";  // not reached if scriptWait tried to switch fibers
}
void unloadFaults() {
    g_unloadOrder += "f";
    int* volatile nowhere = nullptr;
    *nowhere = 1;
}
void unloadB() {
    g_unloadOrder += "B";
    unloadHandlerRegister(g_unloadModule, unloadA);  // too late: never run
}
std::string env(const char* name) {
    char b[64] = "";
    GetEnvironmentVariableA(name, b, sizeof(b));
    return b;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { fprintf(stderr, "usage: reloadtest <testplugin.asi>\n"); return 2; }
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_dir = std::wstring(tmp) + L"vh-reloadtest-mods";
    g_shadowRoot = std::wstring(tmp) + L"vh-reloadtest-copies";
    std::wstring original = g_dir + L"\\testplugin.asi";
    CreateDirectoryW(g_dir.c_str(), nullptr);
    expect(CopyFileW(argv[1], original.c_str(), FALSE) != 0, "plugin placed in the mods folder");
    expect(MH_Initialize() == MH_OK, "MinHook");
    hookModuleNames();
    expect(!g_shadowRoot.empty(), "GetModuleFileName hooked");
    sweepShadows();

    // A file that is no DLL: listed, with the error, and the real plugin still loads.
    {
        HANDLE bad = CreateFileW((g_dir + L"\\broken.asi").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        DWORD n0 = 0;
        WriteFile(bad, "not a dll", 9, &n0, nullptr);
        CloseHandle(bad);
    }
    expect(loadPlugins() == 1, "one plugin loaded");
    {
        char name[64];
        uint32_t err = 0, err2 = 0;
        int count = getPluginCount();
        int a = getPluginInfo(0, name, sizeof(name), &err);
        std::string first(name);
        int b = getPluginInfo(1, name, sizeof(name), &err2);
        std::string second(name);
        expect(count == 2, "getPluginCount: both .asi files");
        bool brokenFirst = first == "broken.asi";
        expect(a > 0 && b > 0 && (brokenFirst ? second == "testplugin.asi" : first == "testplugin.asi" && second == "broken.asi"),
               "getPluginInfo: their names");
        expect(brokenFirst ? err != 0 && err2 == 0 : err == 0 && err2 != 0, "getPluginInfo: 0 for the loaded one, the error for the other");
        expect(getPluginInfo(2, name, sizeof(name), &err) == -1 && name[0] == 0, "getPluginInfo: -1 past the end");
        char tiny[5];
        expect(getPluginInfo(brokenFirst ? 1 : 0, tiny, sizeof(tiny), nullptr) == 14 && strlen(tiny) == 4,
               "getPluginInfo: a short buffer is cut, the whole length returned");
    }
    DeleteFileW((g_dir + L"\\broken.asi").c_str());
    HMODULE first = g_plugins.empty() ? nullptr : g_plugins[0].module;
    if (!first) return 1;
    auto onLoads = [](HMODULE m) {  // the plugin's count of ViceHookOnLoad calls
        auto calls = reinterpret_cast<int (*)()>(GetProcAddress(m, "onLoadCalls"));
        return calls ? calls() : -1;
    };
    expect(onLoads(first) == 1, "ViceHookOnLoad ran once after the plugin loaded");
    wchar_t raw[MAX_PATH];
    g_modNameW(first, raw, MAX_PATH);
    expect(_wcsnicmp(raw, g_shadowRoot.c_str(), g_shadowRoot.size()) == 0, "loaded from a copy");

    auto pathW = reinterpret_cast<DWORD (*)(wchar_t*, DWORD)>(GetProcAddress(first, "pluginPathW"));
    auto pathA = reinterpret_cast<DWORD (*)(char*, DWORD)>(GetProcAddress(first, "pluginPathA"));
    wchar_t w[MAX_PATH];
    DWORD n = pathW(w, MAX_PATH);
    expect(n == original.size() && original == w, "the plugin sees its mods folder path (W)");
    char a[MAX_PATH], want[MAX_PATH];
    WideCharToMultiByte(CP_ACP, 0, original.c_str(), -1, want, MAX_PATH, nullptr, nullptr);
    n = pathA(a, MAX_PATH);
    expect(n == strlen(want) && strcmp(a, want) == 0, "the plugin sees its mods folder path (A)");
    SetLastError(0);
    n = pathW(w, 5);
    expect(n == 5 && wcslen(w) == 4 && GetLastError() == ERROR_INSUFFICIENT_BUFFER, "a short buffer truncates as Windows does");
    wchar_t exe[MAX_PATH];
    expect(GetModuleFileNameW(nullptr, exe, MAX_PATH) > 0 && wcsstr(exe, L"reloadtest"), "other modules are untouched");

    expect(CopyFileW(argv[1], original.c_str(), FALSE) != 0, "the original can be overwritten while loaded");
    keyboardHandlerRegister(reinterpret_cast<KeyboardHandler>(GetProcAddress(first, "pluginPathW")));  // never called
    keyboardHandlerRegister(dummyKeys);
    unloadHandlerRegister(first, unloadA);
    unloadHandlerRegister(first, nullptr);
    unloadHandlerRegister(first, unloadFaults);
    unloadHandlerRegister(first, unloadB);
    unloadHandlerRegister(first, reinterpret_cast<void (*)()>(GetProcAddress(first, "onUnload")));
    unloadHandlerRegister(GetModuleHandleW(nullptr), unloadB);  // not a plugin: never run
    reloadPlugins();
    expect(g_unloadOrder == "AfB", "unload handlers ran once, in order, past the one that faulted");
    expect(g_unloadModule == first && !g_current, "an unload handler runs as a script of its module");
    expect(!g_unloadWaited, "scriptWait returns at once in an unload handler");
    expect(env("VH_TEST_DETACH") == "after onUnload", "the plugin's unload handler ran before its DLL_PROCESS_DETACH");
    expect(g_plugins.size() == 1, "one plugin after the reload");
    HMODULE second = g_plugins.empty() ? nullptr : g_plugins[0].module;
    wchar_t raw2[MAX_PATH] = {};
    if (second) g_modNameW(second, raw2, MAX_PATH);
    expect(wcscmp(raw, raw2) != 0, "the reload loaded a fresh copy");
    expect(second && onLoads(second) == 1, "ViceHookOnLoad ran once after the reload loaded it again");
    expect(GetModuleHandleW(raw) == nullptr, "the old copy is unloaded");
    expect(g_keyboard.size() == 1 && g_keyboard[0] == dummyKeys, "the old plugin's keyboard handler is dropped");

    reloadPlugins();  // the earlier copy folder is free now
    expect(g_unloadOrder == "AfB" && env("VH_TEST_DETACH") == "no onUnload" && g_unload.size() == 1,
           "unload handlers are forgotten with their plugin: the next reload runs none");
    for (auto& p : g_plugins) FreeLibrary(p.module);
    g_plugins.clear();
    sweepShadows();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_shadowRoot + L"\\*-*").c_str(), &fd);
    expect(h == INVALID_HANDLE_VALUE, "copies swept once unloaded");
    if (h != INVALID_HANDLE_VALUE) FindClose(h);
    // An ASI loader (a PC build) loaded the .asi from the mods folder itself: ViceHook does not load it again.
    HMODULE byLoader = LoadLibraryW(original.c_str());
    expect(byLoader && loadPlugins() == 0 && g_plugins.empty(), "an .asi already loaded by an ASI loader is not loaded twice");
    expect(byLoader && onLoads(byLoader) == 0, "ViceHookOnLoad is not called for an .asi ViceHook didn't load");
    if (byLoader) FreeLibrary(byLoader);
    // A ViceHookOnLoad that faults (the first load's start thread has no other guard): caught, the plugin stays loaded.
    SetEnvironmentVariableA("VH_TEST_ONLOAD_FAULT", "1");
    expect(loadPlugins() == 1 && onLoads(g_plugins[0].module) == 1, "a ViceHookOnLoad that faults is caught");
    SetEnvironmentVariableA("VH_TEST_ONLOAD_FAULT", nullptr);
    for (auto& p : g_plugins) FreeLibrary(p.module);
    g_plugins.clear();
    DeleteFileW(original.c_str());

    // A plugin built for another ViceHook build: SpawnLab.asi (built beside testplugin.asi) under a ViceHook.dll that
    // lacks its imports (testplugin.asi under that name) fails with Windows error 127, and the log says what it needs.
    std::wstring built(argv[1]), lab = g_dir + L"\\SpawnLab.asi", hostDir = std::wstring(tmp) + L"vh-reloadtest-host",
                 fake = hostDir + L"\\ViceHook.dll", log = g_dir + L"\\ViceHook.log";
    built.resize(built.find_last_of(L"\\/") + 1);
    CreateDirectoryW(hostDir.c_str(), nullptr);
    if (CopyFileW(argv[1], fake.c_str(), FALSE) && CopyFileW((built + L"SpawnLab.asi").c_str(), lab.c_str(), FALSE)) {
        g_self = LoadLibraryW(fake.c_str());  // plugins bind to the ViceHook.dll already loaded, by its name
        g_log = _wfsopen(log.c_str(), L"w", _SH_DENYNO);
        loadPlugins();
        fclose(g_log);
        g_log = nullptr;
        std::string text;
        if (FILE* f = _wfopen(log.c_str(), L"r")) {
            char b[1024];
            while (fgets(b, sizeof(b), f)) text += b;
            fclose(f);
        }
        uint32_t err = 0;
        getPluginInfo(0, nullptr, 0, &err);
        expect(g_self && err == ERROR_PROC_NOT_FOUND, "a plugin missing ViceHook imports: getPluginInfo gives error 127");
        size_t at = text.find("plugin SpawnLab.asi did not load"), npos = std::string::npos;
        std::string line = at == npos ? "no log line for SpawnLab.asi" : text.substr(at, text.find('\n', at) - at);
        expect(line.find("(Windows error 127): it needs ") != npos &&
                   line.find(", which this ViceHook doesn't have (it was built for another ViceHook build)") != npos,
               ("the log names what it needs: " + line).c_str());
        FreeLibrary(g_self);
        DeleteFileW(log.c_str());
    } else {
        printf("skip a plugin missing ViceHook imports: no SpawnLab.asi beside %ls\n", argv[1]);
    }
    DeleteFileW(fake.c_str());
    RemoveDirectoryW(hostDir.c_str());
    DeleteFileW(lab.c_str());
    sweepShadows();
    RemoveDirectoryW(g_dir.c_str());
    RemoveDirectoryW(g_shadowRoot.c_str());
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
