// ViceMenu under an older ViceHook.dll or another project's build, without the game: build/Release/oldhost.exe
// Copies oldhostvh.dll (ViceHook 0.2.0's 19 exports) to %TEMP%\vh-oldhost\ViceHook.dll with ViceMenu.asi beside it,
// loads both, and checks that ViceMenu loads, logs what that DLL lacks, and runs the notice instead of the menu: a toast
// at start and on its open key. Then the same with oldhostvh_nolog.dll, which lacks logLine as well, so it isn't
// ViceHook at all: ViceMenu's load fails, and it calls nothing in it. Then with no ViceHook.dll at all. Last, the
// ViceHook.dll built here, loaded second beside a plugin: it stays off, and says to remove the older first one.
#include <windows.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {
int g_failed;
void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}

// A file's lines. In the stand-in's ViceHook.log: logLine's lines, "toast: " and each toast, and the name of each
// (un)registration.
std::vector<std::string> logLines(const std::wstring& file) {
    std::vector<std::string> lines;
    std::ifstream in(file.c_str());
    for (std::string l; std::getline(in, l);) lines.push_back(l);
    return lines;
}

bool has(const std::vector<std::string>& lines, const std::string& line) {
    for (auto& l : lines)
        if (l == line) return true;
    return false;
}

std::string utf8(const std::wstring& w) {
    char b[MAX_PATH * 3];
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, b, sizeof(b), nullptr, nullptr);
    return n > 0 ? std::string(b, n - 1) : std::string();
}
}  // namespace

int main() {
    wchar_t exe[MAX_PATH], tmp[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring built = exe;  // build\Release\, where the stand-ins and ViceMenu.asi are
    built.resize(built.find_last_of(L'\\') + 1);
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring dir = std::wstring(tmp) + L"vh-oldhost", host = dir + L"\\ViceHook.dll",
                       menu = dir + L"\\ViceMenu.asi", log = dir + L"\\ViceHook.log", ini = dir + L"\\ViceMenu.ini";
    const DWORD asPlugin = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;  // as ViceHook loads one
    CreateDirectoryW(dir.c_str(), nullptr);
    DeleteFileW(log.c_str());
    expect(CopyFileW((built + L"oldhostvh.dll").c_str(), host.c_str(), FALSE) &&
               CopyFileW((built + L"ViceMenu.asi").c_str(), menu.c_str(), FALSE),
           "ViceHook 0.2.0's stand-in placed as ViceHook.dll, ViceMenu.asi beside it");
    // English, whatever this PC's language, and F6 opens the menu instead of F4.
    const std::vector<std::string> iniLines = {"[menu]", "language=en", "[keys]", "open=F6"};
    {
        std::ofstream out(ini.c_str());
        for (auto& l : iniLines) out << l << "\n";
    }

    // ViceHook.dll is loaded first, as in game: ViceMenu binds to the one already loaded. Without it, ViceMenu would
    // load the real one beside this exe, so it isn't tried then.
    HMODULE vh = LoadLibraryW(host.c_str());
    HMODULE m = vh ? LoadLibraryExW(menu.c_str(), nullptr, asPlugin) : nullptr;
    expect(vh && m, "ViceMenu loads under ViceHook 0.2.0 (it failed with Windows error 127 before)");
    std::vector<std::string> lines = logLines(log);
    std::string lacks;
    for (auto& l : lines)
        if (l.find(" lacks ") != std::string::npos) lacks = l;
    expect(lacks.find("ViceMenu: " + utf8(host) + " (it reports ViceHook 0.2.0) lacks ") == 0,
           "one log line names the ViceHook.dll ViceMenu bound to, and its version");
    expect(lacks.find("holdGameSaves") != std::string::npos && lacks.find("blockGameKey") != std::string::npos &&
               lacks.find("showNotification") == std::string::npos && lacks.find("logLine") == std::string::npos,
           "it lists what that DLL lacks, and nothing it has");
    expect(lacks.find("a mod's installer may have replaced it") != std::string::npos, "it says what may have happened");
    expect(has(lines, "scriptRegister") && has(lines, "keyboardHandlerRegister"),
           "ViceMenu registers a script and its keyboard handler");

    // The script runs as ViceHook runs one, up to each scriptWait, with keys pressed in between. It must be the notice:
    // the menu would call the exports this DLL lacks.
    auto run = [&] { if (m) reinterpret_cast<void (*)()>(GetProcAddress(vh, "oldhostRun"))(); };
    auto key = [&](DWORD vk) { if (m) reinterpret_cast<void (*)(DWORD)>(GetProcAddress(vh, "oldhostKey"))(vk); };
    const std::vector<std::string> notice = {"ViceHook 0.2.0 can't run this ViceMenu: see ViceHook.log",
                                             "Get ViceHook from github.com/0x000NULL/vicehook/releases"};
    auto toasts = [&] {
        std::vector<std::string> t;
        for (auto& l : logLines(log))
            if (l.rfind("toast: ", 0) == 0) t.push_back(l.substr(7));
        return t;
    };
    auto twice = notice;
    twice.insert(twice.end(), notice.begin(), notice.end());
    run();
    lines = logLines(log);
    expect(toasts() == notice && has(lines, "ViceMenu: " + notice[0]) && has(lines, "ViceMenu: " + notice[1]),
           "its script is the notice: two toasts at start, and the same lines in the log");
    run();
    key(VK_F4);
    run();
    expect(toasts().size() == 2, "nothing more on a run without a key, nor on F4, no longer its open key");
    key(VK_F6);
    run();
    expect(toasts() == twice, "its open key from ViceMenu.ini (F6) shows it again");
    if (m) FreeLibrary(m);
    lines = logLines(log);
    expect(has(lines, "scriptUnregister") && has(lines, "keyboardHandlerUnregister"), "unloaded, it unregisters both");
    expect(logLines(ini) == iniLines, "ViceMenu.ini is left as it was");
    FreeLibrary(vh);
    FreeLibrary(vh);  // the delay-load helper's own reference, which stays after ViceMenu is gone
    expect(!GetModuleHandleW(L"ViceHook.dll"), "the stand-in is unloaded");

    // Without logLine (or scriptRegister) it isn't ViceHook at all, such as another project's ViceHook.dll: the load
    // fails, and ViceMenu calls nothing in it, also when Windows sends DLL_PROCESS_DETACH after the failed attach.
    DeleteFileW(log.c_str());
    expect(CopyFileW((built + L"oldhostvh_nolog.dll").c_str(), host.c_str(), FALSE) != 0,
           "a stand-in without logLine placed as ViceHook.dll");
    vh = LoadLibraryW(host.c_str());
    m = vh ? LoadLibraryExW(menu.c_str(), nullptr, asPlugin) : nullptr;
    DWORD err = GetLastError();
    expect(vh && !m && err == ERROR_DLL_INIT_FAILED, "ViceMenu does not load under a DLL without logLine");
    expect(logLines(log).empty(), "and calls nothing in it");
    if (m) FreeLibrary(m);
    FreeLibrary(vh);
    FreeLibrary(vh);  // as above

    // No ViceHook.dll at all, as when an ASI loader loads ViceMenu alone: the delay-load helper raises inside DllMain,
    // and the load fails without a crash. (The case above checks that DLL_PROCESS_DETACH calls nothing: an exception
    // raised there doesn't show here.) The helper searches the default directories, which would find the real
    // ViceHook.dll beside this exe, so they become System32 alone. That is process-wide: this case comes last.
    DeleteFileW(host.c_str());
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    m = LoadLibraryExW(menu.c_str(), nullptr, asPlugin);
    err = GetLastError();
    expect(!m && err == ERROR_DLL_INIT_FAILED && !GetModuleHandleW(L"ViceHook.dll"),
           "with no ViceHook.dll at all, ViceMenu does not load, and nothing crashes");
    if (m) FreeLibrary(m);

    // Last, as both stay loaded: the 0.2.0 stand-in loaded first as ViceHook.dll, then the ViceHook.dll built here from
    // another folder, with a plugin beside it. The built one stays off. Its start thread writes into both logs that
    // the first, being older, is the one to remove, and that the plugin beside the second loads once that one runs.
    DeleteFileW(log.c_str());
    const std::wstring second = dir + L"\\bin\\ViceHook.dll";
    CreateDirectoryW((dir + L"\\bin").c_str(), nullptr);
    std::ofstream((dir + L"\\bin\\Other.asi").c_str());  // empty: only its name is read
    vh = CopyFileW((built + L"oldhostvh.dll").c_str(), host.c_str(), FALSE) ? LoadLibraryW(host.c_str()) : nullptr;
    const bool placed = vh && CopyFileW((built + L"ViceHook.dll").c_str(), second.c_str(), FALSE);
    HMODULE off = placed ? LoadLibraryW(second.c_str()) : nullptr;
    const std::string first = utf8(host) + " (ViceHook 0.2.0) loaded first, so plugins use it, and " + utf8(second) +
                              " (", plugin = "The plugins beside the second (Other.asi) load once it runs";
    const std::string tail = ") stays off: remove or move the first, and the second runs";
    bool toldFirst = false;
    std::string own;  // the built copy's own log, bin\ViceHook.dll.log
    for (int tries = 0; off && tries < 60 && !(toldFirst && own.find(plugin) != std::string::npos); tries++) {
        Sleep(50);
        lines = logLines(log);
        toldFirst = lines.size() == 2 && lines[0].rfind(first, 0) == 0 &&
                    lines[0].size() > tail.size() && lines[0].substr(lines[0].size() - tail.size()) == tail &&
                    lines[1] == plugin;
        own.clear();
        for (auto& l : logLines(second + L".log")) own += l + "\n";
    }
    expect(vh && off && toldFirst, "a ViceHook.dll loaded after an older one stays off, and says in the older one's log "
                                   "to remove or move that one, and that the plugin beside it loads then");
    expect(own.find(first) != std::string::npos && own.find(tail) != std::string::npos &&
               own.find(plugin) != std::string::npos && own.find("remove this file") == std::string::npos,
           "its own log says the same, and not to remove itself");
    // A renamed copy beside the first, with Leonida Undead's ZombieMode.asi there too: removing the first isn't enough
    // (a renamed copy stays off by its name), and ZombieMode.asi needs the first.
    const std::wstring renamed = dir + L"\\ViceHook (2).dll", zombie = dir + L"\\ZombieMode.asi";
    std::ofstream(zombie.c_str());
    const bool placed2 = CopyFileW((built + L"ViceHook.dll").c_str(), renamed.c_str(), FALSE) != 0;
    HMODULE off2 = placed2 ? LoadLibraryW(renamed.c_str()) : nullptr;
    const std::string renamedLine = utf8(host) + " (ViceHook 0.2.0) loaded first, so plugins use it, and " +
                                    utf8(renamed) + " (";
    const std::string renamedTail = ") stays off: remove or move the first, and rename the second ViceHook.dll. But "
                                    "ZombieMode.asi beside the first needs that one: to keep Leonida Undead, remove "
                                    "the second instead";
    bool toldRename = false;
    for (int tries = 0; off2 && tries < 60 && !toldRename; tries++) {
        Sleep(50);
        for (auto& l : logLines(log))
            if (l.rfind(renamedLine, 0) == 0 && l.size() > renamedTail.size() &&
                l.substr(l.size() - renamedTail.size()) == renamedTail)
                toldRename = true;
    }
    expect(toldRename,
           "a renamed copy after an older one says to rename it too, and that ZombieMode.asi needs the first");
    DeleteFileW(zombie.c_str());

    DeleteFileW(menu.c_str());
    DeleteFileW(log.c_str());
    DeleteFileW(ini.c_str());
    RemoveDirectoryW(dir.c_str());
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
