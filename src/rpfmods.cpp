// vicerpf mods from plugins (rpfModInstall, rpfModUninstall, rpfModList, rpfModJobState, rpfModJobOutput, rpfModInfo;
// docs/PLUGINS.md "vicerpf mods").
//
// vicerpf (github.com/0x000NULL/vicerpf) rebuilds the game's archives and texture stores with a mod's files in them,
// into rpf\ of the mods folder, and its loader (vicerpf_mods.dll) gives the game those copies when it opens the
// originals. ViceHook runs vicerpf.exe as a child process, one job at a time on a worker thread of its own, so a
// rebuild (seconds to many minutes) never holds up the game. The game opens its archives and stores at boot, so what a
// job builds is used from the next start.
//
// Where vicerpf.exe is: ViceHook.ini [vicerpf] exe=, else %LOCALAPPDATA%\ViceHook\vicerpf\vicerpf.exe (where
// install.bat puts the copy the release zip carries), else vicerpf\vicerpf.exe beside ViceHook.dll, else PATH.
// The game folder: ViceHook.ini [vicerpf] game=, else VICEHOOK_GAME_DIR, else the folder the game pictures come from,
// else the one install.bat remembered (%LOCALAPPDATA%\ViceHook\installer.json "gameDir").
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"
#include "gamepictures.h"

#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr size_t kMaxOutput = 256 * 1024;  // a job keeps the last 256 KiB of what vicerpf printed
constexpr size_t kMaxJobs = 256;           // older jobs are forgotten (rpfModJobState says VH_RPFMOD_UNKNOWN)

struct Job {
    int id = 0;
    std::vector<std::wstring> args;   // after vicerpf.exe
    bool loader = false;              // put vicerpf_mods.dll beside ViceHook.dll first, when it isn't there
    std::atomic<int> state{VH_RPFMOD_QUEUED};
    std::mutex lock;                  // guards output
    std::string output;
};

std::mutex g_lock;                    // guards everything below
std::condition_variable g_wake;
std::deque<std::shared_ptr<Job>> g_jobs;  // every job kept, oldest first
std::deque<std::shared_ptr<Job>> g_queue; // waiting to run
int g_nextId = 1;
bool g_worker = false;

std::wstring wide(const char* s) {
    if (!s || !*s) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring w(n - 1, 0);
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w.data(), n);
    return w;
}

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

bool isFile(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}
bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

// P as a full path: a relative one (no drive, not starting with \ or /) is from ViceHook's folder.
std::wstring absolute(const std::wstring& p) {
    if (p.empty()) return p;
    const bool rooted = p[0] == L'\\' || p[0] == L'/' || (p.size() > 1 && p[1] == L':');
    const std::wstring full = rooted ? p : vhDir() + L"\\" + p;
    DWORD n = GetFullPathNameW(full.c_str(), 0, nullptr, nullptr);
    if (!n) return full;
    std::wstring out(n, 0);  // on the heap: a plugin's script fiber has a small stack
    n = GetFullPathNameW(full.c_str(), n, out.data(), nullptr);
    if (!n || n >= out.size()) return full;
    out.resize(n);
    return out;
}

std::wstring iniValue(const wchar_t* key) {
    wchar_t buf[1024] = {};
    GetPrivateProfileStringW(L"vicerpf", key, L"", buf, 1024, (vhDir() + L"\\ViceHook.ini").c_str());
    return absolute(buf);  // a relative exe= or game= is from ViceHook's folder, as other paths are
}

std::wstring localAppData() { return gamepic::env(L"LOCALAPPDATA"); }

std::wstring findExe();  // below runVicerpf: with more than one copy it asks each for its version

// "gameDir" of install.bat's settings file: a JSON string, as gamepic::vodkaFolder reads VODKA's.
std::wstring installerGameDir() {
    auto l = localAppData();
    if (l.empty()) return {};
    FILE* f = nullptr;
    _wfopen_s(&f, (l + L"\\ViceHook\\installer.json").c_str(), L"rb");
    if (!f) return {};
    std::string s(65536, 0);
    s.resize(fread(s.data(), 1, s.size(), f));
    fclose(f);
    size_t pos = s.find("\"gameDir\"");
    if (pos == s.npos || (pos = s.find(':', pos + 9)) == s.npos) return {};
    pos = s.find_first_not_of(" \t\r\n", pos + 1);
    if (pos == s.npos || s[pos] != '"') return {};
    std::string path;
    for (++pos; pos < s.size() && s[pos] != '"'; ++pos) {
        if (s[pos] == '\\' && (++pos == s.size() || (s[pos] != '\\' && s[pos] != '/'))) return {};
        path += s[pos];
    }
    return pos < s.size() ? wide(path.c_str()) : std::wstring{};
}

bool isGameDir(const std::wstring& d) { return !d.empty() && isFile(d + L"\\game_scarlett_master.exe"); }

std::wstring findGame() {
    if (auto d = iniValue(L"game"); !d.empty()) return isGameDir(d) ? d : std::wstring{};
    if (auto d = gamepic::env(L"VICEHOOK_GAME_DIR"); isGameDir(d)) return d;
    const std::wstring suffix = L"\\data\\ttdb\\ui\\ttdb_ui.ttpf";
    std::wstring store = gamepic::storePath(vhDir());
    if (store.size() > suffix.size()) {
        std::wstring d = store.substr(0, store.size() - suffix.size());
        if (isGameDir(d)) return d;
    }
    if (auto d = installerGameDir(); isGameDir(d)) return d;
    return {};
}

// One argument as CommandLineToArgvW reads it back (backslashes doubled only before a quote).
void appendArg(std::wstring& cmd, const std::wstring& a) {
    if (!cmd.empty()) cmd += L' ';
    if (!a.empty() && a.find_first_of(L" \t\n\v\"") == std::wstring::npos) { cmd += a; return; }
    cmd += L'"';
    for (size_t i = 0;; ++i) {
        size_t slashes = 0;
        while (i < a.size() && a[i] == L'\\') { ++i; ++slashes; }
        if (i == a.size()) { cmd.append(slashes * 2, L'\\'); break; }
        if (a[i] == L'"') { cmd.append(slashes * 2 + 1, L'\\'); cmd += L'"'; }
        else { cmd.append(slashes, L'\\'); cmd += a[i]; }
    }
    cmd += L'"';
}

void say(Job& j, const std::string& s) {
    std::lock_guard<std::mutex> g(j.lock);
    j.output += s;
    if (j.output.size() > kMaxOutput) {
        size_t cut = j.output.size() - kMaxOutput;
        while (cut < j.output.size() && (static_cast<unsigned char>(j.output[cut]) & 0xC0) == 0x80) ++cut;  // a whole character
        j.output.erase(0, cut);
    }
}

void fail(Job& j, const std::string& why) {
    say(j, why + "\n");
    vhLog("vicerpf job %d failed: %s", j.id, why.c_str());
    j.state = VH_RPFMOD_FAILED;
}

// Runs vicerpf.exe with the job's arguments; its stdout and stderr go into the job's output. The exit code, or -1 when
// it didn't start.
int runVicerpf(Job& j, const std::wstring& exe) {
    std::wstring cmd;
    appendArg(cmd, exe);
    for (auto& a : j.args) appendArg(cmd, a);
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return -1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    // Only the pipe and NUL are inherited, not every inheritable handle the game has: a handle list
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof(si);
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nul;  // vicerpf never waits on a question: it reads NUL and takes the answer as no
    si.StartupInfo.hStdOutput = wr;
    si.StartupInfo.hStdError = wr;
    HANDLE inherit[2] = {wr, nul};
    SIZE_T attrSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attrSize);
    std::vector<unsigned char> attrs(attrSize);
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attrs.data());
    const BOOL listMade = InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attrSize);
    BOOL ok = nul != INVALID_HANDLE_VALUE && listMade &&
              UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit, sizeof(inherit),
                                        nullptr, nullptr);
    PROCESS_INFORMATION pi{};
    std::wstring dir = exe.substr(0, exe.find_last_of(L"\\/"));
    if (ok)
        ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
                            CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT, nullptr, dir.c_str(),
                            &si.StartupInfo, &pi);
    DWORD err = GetLastError();
    if (listMade) DeleteProcThreadAttributeList(si.lpAttributeList);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(rd);
        say(j, "vicerpf.exe did not start (Windows error " + std::to_string(err) + ")\n");
        return -1;
    }
    char buf[4096];
    DWORD n = 0;
    while (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n) say(j, std::string(buf, n));
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}

// "vicerpf 0.7.0" as 0x000700 (a<<16 | b<<8 | c); -1 when the text isn't that
int versionIn(const std::string& s) {
    unsigned a = 0, b = 0, c = 0;
    const size_t at = s.find("vicerpf ");
    if (at == std::string::npos || sscanf_s(s.c_str() + at + 8, "%u.%u.%u", &a, &b, &c) != 3 || a > 255 || b > 255 || c > 255) return -1;
    return static_cast<int>(a << 16 | b << 8 | c);
}

// What a copy of vicerpf.exe says it is (`--version`), asked once per file (path, size, time stamp); -1 when it doesn't answer
int exeVersion(const std::wstring& exe) {
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (!GetFileAttributesExW(exe.c_str(), GetFileExInfoStandard, &fa)) return -1;
    static std::mutex lock;
    static std::vector<std::pair<std::wstring, int>> known;
    wchar_t stamp[96];
    swprintf_s(stamp, L"|%lu.%lu|%lu.%lu", fa.nFileSizeHigh, fa.nFileSizeLow, fa.ftLastWriteTime.dwHighDateTime, fa.ftLastWriteTime.dwLowDateTime);
    const std::wstring key = exe + stamp;
    {
        std::lock_guard<std::mutex> g(lock);
        for (auto& k : known)
            if (k.first == key) return k.second;
    }
    Job j;
    j.args = {L"--version"};
    const int code = runVicerpf(j, exe);
    const int v = code == 0 ? versionIn(j.output) : -1;
    std::lock_guard<std::mutex> g(lock);
    known.push_back({key, v});
    return v;
}

std::wstring findExe() {
    if (auto p = iniValue(L"exe"); !p.empty()) return isFile(p) ? p : std::wstring{};  // named by the player: used as it is
    // The copies there may be: install.bat's in %LOCALAPPDATA%, one in vicerpf\ beside ViceHook.dll, one on PATH. One copy is
    // used as it is; with several the newest wins (an old copy left in one place beat a newer one before), the first named on a tie.
    std::vector<std::wstring> copies;
    auto add = [&](const std::wstring& p) {
        if (p.empty() || !isFile(p)) return;
        for (auto& q : copies)
            if (!_wcsicmp(q.c_str(), p.c_str())) return;
        copies.push_back(p);
    };
    if (auto l = localAppData(); !l.empty()) add(l + L"\\ViceHook\\vicerpf\\vicerpf.exe");
    add(vhDir() + L"\\vicerpf\\vicerpf.exe");
    wchar_t buf[MAX_PATH];
    DWORD n = SearchPathW(nullptr, L"vicerpf.exe", nullptr, MAX_PATH, buf, nullptr);
    if (n && n < MAX_PATH) add(std::wstring(buf, n));
    if (copies.empty()) return {};
    if (copies.size() == 1) return copies[0];
    size_t best = 0;
    int bestVersion = -2;
    for (size_t i = 0; i < copies.size(); i++) {
        const int v = exeVersion(copies[i]);
        if (v > bestVersion) best = i, bestVersion = v;
    }
    static std::wstring said;
    if (said != copies[best]) {
        said = copies[best];
        vhLog("vicerpf: %zu copies found, using %s (%s)", copies.size(), narrow(copies[best]).c_str(),
              bestVersion < 0 ? "it gave no version" : (std::to_string(bestVersion >> 16) + "." + std::to_string((bestVersion >> 8) & 255) + "." + std::to_string(bestVersion & 255)).c_str());
    }
    return copies[best];
}

void runJob(Job& j) {
    j.state = VH_RPFMOD_RUNNING;
    const std::wstring exe = findExe();
    if (exe.empty()) {
        return fail(j, iniValue(L"exe").empty()
                           ? "vicerpf.exe not found: run install.bat from the ViceHook release zip, or name it in "
                             "ViceHook.ini [vicerpf] exe="
                           : "ViceHook.ini [vicerpf] exe= names no file");
    }
    if (j.loader && !isFile(vhDir() + L"\\vicerpf_mods.dll")) {
        // The loader from beside vicerpf.exe, as install.bat takes it. The layer loads it at the next start.
        std::wstring from = exe.substr(0, exe.find_last_of(L"\\/")) + L"\\vicerpf_mods.dll";
        if (!isFile(from)) return fail(j, "vicerpf_mods.dll is neither in the mods folder nor beside vicerpf.exe");
        if (!CopyFileW(from.c_str(), (vhDir() + L"\\vicerpf_mods.dll").c_str(), TRUE)) {
            const DWORD err = GetLastError();
            if (!isFile(vhDir() + L"\\vicerpf_mods.dll"))
                return fail(j, "vicerpf_mods.dll could not be copied into the mods folder (Windows error " + std::to_string(err) + ")");
        }
        say(j, "vicerpf_mods.dll added to the mods folder (vicerpf's mod loader)\n");
        vhLog("vicerpf_mods.dll copied into the mods folder from %s", narrow(from).c_str());
    }
    vhLog("vicerpf job %d: %s", j.id, narrow(j.args.empty() ? L"" : j.args[0] + L" " + (j.args.size() > 1 ? j.args[1] : L"")).c_str());
    const int code = runVicerpf(j, exe);
    if (code != 0) return fail(j, "vicerpf exited with " + std::to_string(code));
    vhLog("vicerpf job %d done", j.id);
    j.state = VH_RPFMOD_DONE;
}

void worker() {
    for (;;) {
        std::shared_ptr<Job> j;
        {
            std::unique_lock<std::mutex> g(g_lock);
            g_wake.wait(g, [] { return !g_queue.empty(); });
            j = g_queue.front();
            g_queue.pop_front();
        }
        runJob(*j);
    }
}

// A new job: queued, or failed at once with WHY when WHY isn't empty. Returns its id.
int submit(std::vector<std::wstring> args, bool loader, const std::string& why = {}) {
    auto j = std::make_shared<Job>();
    j->args = std::move(args);
    j->loader = loader;
    std::lock_guard<std::mutex> g(g_lock);
    j->id = g_nextId++;
    g_jobs.push_back(j);
    if (g_jobs.size() > kMaxJobs) g_jobs.pop_front();
    if (!why.empty()) {
        fail(*j, why);
        return j->id;
    }
    g_queue.push_back(j);
    if (!g_worker) {
        g_worker = true;
        std::thread(worker).detach();
    }
    g_wake.notify_one();
    return j->id;
}

std::shared_ptr<Job> find(int id) {
    std::lock_guard<std::mutex> g(g_lock);
    for (auto& j : g_jobs)
        if (j->id == id) return j;
    return nullptr;
}


}  // namespace

std::wstring vicerpfExe() { return findExe(); }

// gameatlas.cpp: vicerpf.exe run with ARGS and waited for, as rpfModInstall's jobs run (its output in OUTPUT). The
// exit code, or -1 when there is no vicerpf.exe or it didn't start; GAME gets the game's folder, empty when not found.
int vicerpfRunNow(const std::vector<std::wstring>& args, std::string* output, std::wstring* game) {
    *game = findGame();
    if (args.empty()) return 0;  // only the game's folder
    const std::wstring exe = findExe();
    Job j;
    j.args = args;
    const int code = exe.empty() ? (say(j, "vicerpf.exe not found\n"), -1) : runVicerpf(j, exe);
    *output = j.output;
    return code;
}

VH_API int rpfModInstall(const char* utf8Path) {
    const std::wstring path = wide(utf8Path);
    if (path.empty()) return submit({}, false, "rpfModInstall: no path given (or it is not UTF-8)");
    const std::wstring full = absolute(path);
    if (!exists(full)) return submit({}, false, "rpfModInstall: no folder or zip at " + narrow(full));
    const std::wstring game = findGame();
    if (game.empty())
        return submit({}, false, "the game folder was not found: name it in ViceHook.ini [vicerpf] game= (the folder with "
                                 "game_scarlett_master.exe)");
    return submit({L"mod", L"install", game, full, L"--mods", vhDir()}, true);
}

VH_API int rpfModUninstall(const char* utf8Name) {
    const std::wstring name = wide(utf8Name);
    if (name.empty()) return submit({}, false, "rpfModUninstall: no mod name given (or it is not UTF-8)");
    for (wchar_t c : name)
        if (c < 32) return submit({}, false, "rpfModUninstall: the name has a control character");
    if (name[0] == L'-') return submit({}, false, "rpfModUninstall: a name can't start with - (vicerpf would read it as an option)");
    const std::wstring game = findGame();
    if (game.empty())
        return submit({}, false, "the game folder was not found: name it in ViceHook.ini [vicerpf] game= (the folder with "
                                 "game_scarlett_master.exe)");
    return submit({L"mod", L"uninstall", game, name, L"--mods", vhDir()}, false);
}

VH_API int rpfModList() { return submit({L"mod", L"list", L"--json", L"--mods", vhDir()}, false); }

VH_API int rpfModJobState(int job) {
    auto j = find(job);
    return j ? j->state.load() : VH_RPFMOD_UNKNOWN;
}

VH_API int rpfModJobOutput(int job, char* out, int cap) {
    auto j = find(job);
    std::string s;
    if (j) {
        std::lock_guard<std::mutex> g(j->lock);
        s = j->output;
    }
    copyUtf8(out, cap, s.c_str());
    return j ? static_cast<int>(s.size()) : -1;
}

VH_API int rpfModInfo(char* out, int cap) {
    const std::wstring exe = findExe(), game = findGame();
    std::string s = "vicerpf: " + (exe.empty() ? std::string("not found") : narrow(exe)) +
                    "\ngame folder: " + (game.empty() ? std::string("not found") : narrow(game)) +
                    "\nmods folder: " + narrow(vhDir()) +
                    "\nloader: " + (isFile(vhDir() + L"\\vicerpf_mods.dll") ? "vicerpf_mods.dll present" : "not installed yet");
    copyUtf8(out, cap, s.c_str());
    return static_cast<int>(s.size());
}
