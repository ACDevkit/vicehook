// rpfmodtest FAKEVICERPF.EXE: the vicerpf mod exports (src/rpfmods.cpp) against a stand-in vicerpf.exe
// (tests/fakevicerpf.cpp), in a folder of its own under %TEMP%: arguments as vicerpf gets them (spaces, a trailing
// backslash, quotes, non-ASCII), the loader put beside ViceHook.dll once, exit codes, jobs run one at a time in order,
// refusals with their reason, and the info text.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"

#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

static std::wstring g_dir;
const std::wstring& vhDir() { return g_dir; }
void vhLog(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}
void copyUtf8(char* out, int cap, const char* s) {
    if (!out || cap <= 0) return;
    size_t n = strlen(s);
    if (n >= size_t(cap)) {
        n = cap - 1;
        while (n && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    }
    memcpy(out, s, n);
    out[n] = 0;
}

static int g_fail = 0;
#define CHECK(c)                                                       \
    do {                                                               \
        if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } \
    } while (0)

static std::string utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

static int wait(int job) {
    for (int i = 0; i < 1000; ++i) {
        int s = rpfModJobState(job);
        if (s == VH_RPFMOD_DONE || s == VH_RPFMOD_FAILED) return s;
        Sleep(10);
    }
    return rpfModJobState(job);
}

static std::string output(int job) {
    int n = rpfModJobOutput(job, nullptr, 0);
    std::string s(n > 0 ? n + 1 : 1, 0);
    rpfModJobOutput(job, s.data(), int(s.size()));
    s.resize(strlen(s.c_str()));
    return s;
}

static int g_stamp;

static void touch(const std::wstring& p) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

static void ini(const std::wstring& exe, const std::wstring& game) {
    std::wstring f = g_dir + L"\\ViceHook.ini";
    WritePrivateProfileStringW(L"vicerpf", L"exe", exe.c_str(), f.c_str());
    WritePrivateProfileStringW(L"vicerpf", L"game", game.c_str(), f.c_str());
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { printf("usage: rpfmodtest FAKEVICERPF.EXE\n"); return 2; }
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    const std::wstring root = std::wstring(tmp) + L"vh-rpfmodtest-" + std::to_wstring(GetCurrentProcessId());
    g_dir = root + L"\\mods";
    const std::wstring tool = root + L"\\tool", game = root + L"\\game \u00e9", mod = root + L"\\my mod \u00fc\\";
    for (auto& d : {root, g_dir, tool, game}) CreateDirectoryW(d.c_str(), nullptr);
    CreateDirectoryW(mod.c_str(), nullptr);
    const std::wstring exe = tool + L"\\vicerpf.exe";
    CHECK(CopyFileW(argv[1], exe.c_str(), FALSE));
    touch(tool + L"\\vicerpf_mods.dll");
    touch(game + L"\\game_scarlett_master.exe");

    // No vicerpf named and none found: refused with the reason (PATH and %LOCALAPPDATA% are pointed away first)
    SetEnvironmentVariableW(L"PATH", root.c_str());
    SetEnvironmentVariableW(L"LOCALAPPDATA", root.c_str());
    SetEnvironmentVariableW(L"VICEHOOK_GAME_DIR", nullptr);
    ini(L"", game);
    int j = rpfModList();
    CHECK(j > 0 && wait(j) == VH_RPFMOD_FAILED);
    CHECK(output(j).find("vicerpf.exe not found") != std::string::npos);
    ini(tool + L"\\nothing.exe", game);
    j = rpfModList();
    CHECK(wait(j) == VH_RPFMOD_FAILED && output(j).find("names no file") != std::string::npos);

    // The copy beside ViceHook.dll (vicerpf\vicerpf.exe) is found without the ini
    ini(L"", game);
    CreateDirectoryW((g_dir + L"\\vicerpf").c_str(), nullptr);
    CHECK(CopyFileW(argv[1], (g_dir + L"\\vicerpf\\vicerpf.exe").c_str(), FALSE));
    j = rpfModList();
    CHECK(wait(j) == VH_RPFMOD_DONE);
    CHECK(output(j).find("{\"name\":\"fake-mod\"") != std::string::npos);
    CHECK(output(j).find("arg: --json") != std::string::npos);

    // Two copies: the newest wins, not the first found (the %LOCALAPPDATA% copy is looked at first); a tie keeps the first
    {
        const std::wstring local = root + L"\\ViceHook\\vicerpf", beside = g_dir + L"\\vicerpf";
        std::filesystem::create_directories(local);
        CHECK(CopyFileW(argv[1], (local + L"\\vicerpf.exe").c_str(), FALSE));
        auto version = [&](const std::wstring& dir, const char* v) {
            FILE* f = nullptr;
            if (!_wfopen_s(&f, (dir + L"\\version.txt").c_str(), L"wb") && f) fputs(v, f), fclose(f);
            FILETIME now;  // the stamp the version is remembered by: a new time says it changed
            GetSystemTimeAsFileTime(&now);
            HANDLE h = CreateFileW((dir + L"\\vicerpf.exe").c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h != INVALID_HANDLE_VALUE) now.dwLowDateTime += 1000000 * (++g_stamp), SetFileTime(h, nullptr, nullptr, &now), CloseHandle(h);
        };
        SetEnvironmentVariableW(L"FAKE_VICERPF_SHOWEXE", L"1");
        auto ranFrom = [&]() { int k = rpfModList(); wait(k); return output(k); };
        version(local, "0.6.0"), version(beside, "0.7.0");
        std::string o2 = ranFrom();
        CHECK(o2.find("exe: " + utf8(beside) + "\\vicerpf.exe") != std::string::npos);
        version(local, "0.9.1"), version(beside, "0.7.0");
        o2 = ranFrom();
        CHECK(o2.find("exe: " + utf8(local) + "\\vicerpf.exe") != std::string::npos);
        version(local, "0.7.0"), version(beside, "0.7.0");
        o2 = ranFrom();
        CHECK(o2.find("exe: " + utf8(local) + "\\vicerpf.exe") != std::string::npos);  // a tie: the first looked at
        version(local, "0.10.2"), version(beside, "0.9.0");  // 0.10 is newer than 0.9, not older as text
        o2 = ranFrom();
        CHECK(o2.find("exe: " + utf8(local) + "\\vicerpf.exe") != std::string::npos);
        ini(beside + L"\\vicerpf.exe", game);  // named in the ini: used as named, whatever the others are
        version(local, "9.9.9");
        o2 = ranFrom();
        CHECK(o2.find("exe: " + utf8(beside) + "\\vicerpf.exe") != std::string::npos);
        ini(L"", game);
        SetEnvironmentVariableW(L"FAKE_VICERPF_SHOWEXE", nullptr);
        std::filesystem::remove_all(root + L"\\ViceHook");
        DeleteFileW((beside + L"\\version.txt").c_str());
    }

    // Install: every argument arrives as given, the loader is copied once, stderr is kept
    ini(exe, game);
    CHECK(GetFileAttributesW((g_dir + L"\\vicerpf_mods.dll").c_str()) == INVALID_FILE_ATTRIBUTES);
    j = rpfModInstall(utf8(mod).c_str());
    CHECK(wait(j) == VH_RPFMOD_DONE);
    std::string o = output(j);
    printf("%s", o.c_str());
    CHECK(o.find("arg: mod\narg: install\narg: " + utf8(game) + "\narg: " + utf8(mod) + "\narg: --mods\narg: " + utf8(g_dir) + "\n") != std::string::npos);
    CHECK(o.find("vicerpf_mods.dll added") != std::string::npos);
    CHECK(o.find("on stderr") != std::string::npos);
    CHECK(GetFileAttributesW((g_dir + L"\\vicerpf_mods.dll").c_str()) != INVALID_FILE_ATTRIBUTES);
    j = rpfModInstall(utf8(mod).c_str());
    CHECK(wait(j) == VH_RPFMOD_DONE && output(j).find("vicerpf_mods.dll added") == std::string::npos);

    // A relative path is from ViceHook's folder
    CreateDirectoryW((g_dir + L"\\packs").c_str(), nullptr);
    j = rpfModInstall("packs");
    CHECK(wait(j) == VH_RPFMOD_DONE && output(j).find("arg: " + utf8(g_dir) + "\\packs\n") != std::string::npos);

    // Refusals: no such path, no path, a control character, no game folder
    j = rpfModInstall("C:\\no\\such\\mod");
    CHECK(rpfModJobState(j) == VH_RPFMOD_FAILED && output(j).find("no folder or zip") != std::string::npos);
    j = rpfModInstall(nullptr);
    CHECK(rpfModJobState(j) == VH_RPFMOD_FAILED);
    j = rpfModUninstall("bad\nname");
    CHECK(rpfModJobState(j) == VH_RPFMOD_FAILED && output(j).find("control character") != std::string::npos);
    ini(exe, root);  // no game_scarlett_master.exe there
    j = rpfModUninstall("fake-mod");
    CHECK(rpfModJobState(j) == VH_RPFMOD_FAILED && output(j).find("game folder was not found") != std::string::npos);
    ini(exe, game);

    // vicerpf's exit code decides
    SetEnvironmentVariableW(L"FAKE_VICERPF_EXIT", L"3");
    j = rpfModUninstall("fake-mod");
    CHECK(wait(j) == VH_RPFMOD_FAILED && output(j).find("exited with 3") != std::string::npos);
    SetEnvironmentVariableW(L"FAKE_VICERPF_EXIT", nullptr);

    // One job at a time, in order
    SetEnvironmentVariableW(L"FAKE_VICERPF_SLEEP", L"400");
    int a = rpfModList(), b = rpfModUninstall("fake-mod");
    Sleep(150);
    CHECK(rpfModJobState(a) == VH_RPFMOD_RUNNING);
    CHECK(rpfModJobState(b) == VH_RPFMOD_QUEUED);
    CHECK(wait(a) == VH_RPFMOD_DONE && wait(b) == VH_RPFMOD_DONE);
    SetEnvironmentVariableW(L"FAKE_VICERPF_SLEEP", nullptr);
    CHECK(output(b).find("arg: uninstall\narg: " + utf8(game) + "\narg: fake-mod\n") != std::string::npos);
    j = rpfModUninstall("say \"hi\" \\");  // a quote and a trailing backslash reach vicerpf as they are
    CHECK(wait(j) == VH_RPFMOD_DONE && output(j).find("arg: say \"hi\" \\\n") != std::string::npos);

    // A relative exe= is from ViceHook's folder; VICEHOOK_GAME_DIR stands in for game=; a name can't look like an option
    ini(L"vicerpf\\vicerpf.exe", L"");
    SetEnvironmentVariableW(L"VICEHOOK_GAME_DIR", game.c_str());
    j = rpfModUninstall("fake-mod");
    CHECK(wait(j) == VH_RPFMOD_DONE && output(j).find("arg: " + utf8(game) + "\n") != std::string::npos);
    SetEnvironmentVariableW(L"VICEHOOK_GAME_DIR", nullptr);
    // VODKA's Linux launcher names the game folder in LARP_GAME_DIR: found through the picture store under it
    std::filesystem::create_directories(game + L"\\data\\ttdb\\ui");
    touch(game + L"\\data\\ttdb\\ui\\ttdb_ui.ttpf");
    SetEnvironmentVariableW(L"LARP_GAME_DIR", game.c_str());
    j = rpfModUninstall("fake-mod");
    CHECK(wait(j) == VH_RPFMOD_DONE && output(j).find("arg: " + utf8(game) + "\n") != std::string::npos);
    SetEnvironmentVariableW(L"LARP_GAME_DIR", nullptr);
    ini(exe, game);
    j = rpfModUninstall("--force");
    CHECK(rpfModJobState(j) == VH_RPFMOD_FAILED && output(j).find("can't start with -") != std::string::npos);

    // Unknown jobs, a cut output, the info text
    CHECK(rpfModJobState(999999) == VH_RPFMOD_UNKNOWN && rpfModJobOutput(999999, nullptr, 0) == -1);
    char small[8];
    CHECK(rpfModJobOutput(b, small, sizeof(small)) > 7 && strlen(small) == 7);
    char info[2048];
    int n = rpfModInfo(info, sizeof(info));
    printf("%s\n", info);
    CHECK(n == int(strlen(info)) && strstr(info, "vicerpf_mods.dll present") && strstr(info, utf8(exe).c_str()));

    // Local only: the real vicerpf.exe, game folder and a small mod (rpfmodtest FAKE VICERPF.EXE GAMEDIR MODDIR):
    // install into this test's own mods folder, list it, uninstall it. Never a layer's mods folder.
    if (argc >= 5) {
        ini(argv[2], argv[3]);
        DeleteFileW((g_dir + L"\\vicerpf_mods.dll").c_str());
        const std::wstring realDir = std::wstring(argv[2]).substr(0, std::wstring(argv[2]).find_last_of(L"\\/"));
        const bool haveLoader = GetFileAttributesW((realDir + L"\\vicerpf_mods.dll").c_str()) != INVALID_FILE_ATTRIBUTES;
        j = rpfModInstall(utf8(argv[4]).c_str());
        for (int i = 0; i < 6000 && rpfModJobState(j) < VH_RPFMOD_DONE && rpfModJobState(j) != VH_RPFMOD_FAILED; ++i) Sleep(100);
        o = output(j);
        printf("real install (job %d, state %d):\n%s\n", j, rpfModJobState(j), o.c_str());
        CHECK(rpfModJobState(j) == VH_RPFMOD_DONE || !haveLoader);
        if (rpfModJobState(j) == VH_RPFMOD_DONE) {
            CHECK(GetFileAttributesW((g_dir + L"\\rpf").c_str()) != INVALID_FILE_ATTRIBUTES);
            j = rpfModList();
            CHECK(wait(j) == VH_RPFMOD_DONE);
            std::string list = output(j);
            printf("real list:\n%s\n", list.c_str());
            size_t at = list.find("\"name\":\"");
            CHECK(at != std::string::npos);
            if (at != std::string::npos) {
                std::string name = list.substr(at + 8, list.find('"', at + 8) - at - 8);
                j = rpfModUninstall(name.c_str());
                for (int i = 0; i < 6000 && rpfModJobState(j) < VH_RPFMOD_DONE && rpfModJobState(j) != VH_RPFMOD_FAILED; ++i) Sleep(100);
                printf("real uninstall %s (state %d):\n%s\n", name.c_str(), rpfModJobState(j), output(j).c_str());
                CHECK(rpfModJobState(j) == VH_RPFMOD_DONE);
            }
        }
    }

    std::error_code ec;
    std::filesystem::remove_all(root, ec);
    printf(g_fail ? "rpfmodtest: %d FAILED\n" : "rpfmodtest: all passed\n", g_fail);
    return g_fail ? 1 : 0;
}
