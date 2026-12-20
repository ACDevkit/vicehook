// The update check (updatesState, updatesAnswer, updatesCheck, updatesStatus, updatesList; docs/PLUGINS.md "Update check").
//
// Off unless the player says yes, and ViceHook.ini [updates] check = 1 says so. With it off no code here talks to the
// network. With it on, once per start (about 15 s after the first frame), and when a menu calls updatesCheck, ViceHook
// asks GitHub for the latest release of its own repo and of each plugin whose manifest names one:
//   GET https://api.github.com/repos/OWNER/REPO/releases/latest   with the User-Agent "ViceHook"
// Nothing else is sent. Nothing is downloaded: the answer gives the release's tag and each file's SHA-256, which a menu
// shows so the player can check the file. A plugin's manifest (MyPlugin.manifest.ini beside MyPlugin.asi) says where:
//   [plugin]
//   version = 1.2.0          the version this file is
//   github = owner/repo      where its releases are
//   asset = MyPlugin-        the start of the release file's name (the first file that starts so, not a .sha256)
//
// The self-test reads the answers from files instead of GitHub: with ViceHookTest.asi loaded, updates-fixture\OWNER-REPO.json
// beside ViceHook.dll is read when it exists (OWNER-REPO with the slash as a dash). A player's game has no ViceHookTest.asi.
// The old answer of the update check in ViceMenu (ViceMenu.ini [menu] checkUpdates) is taken over once.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"

#include <winhttp.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#pragma comment(lib, "winhttp.lib")

namespace {

// "v1.2.3" or "1.2.3" as 0x010203; -1 when it isn't one
int versionOf(const std::string& s) {
    unsigned a = 0, b = 0, c = 0;
    const char* p = s.c_str() + (!s.empty() && (s[0] == 'v' || s[0] == 'V') ? 1 : 0);
    if (sscanf_s(p, "%u.%u.%u", &a, &b, &c) != 3 || a > 255 || b > 255 || c > 255) return -1;
    return static_cast<int>(a << 16 | b << 8 | c);
}
std::string versionText(int v) {
    char b[24];
    snprintf(b, sizeof(b), "%d.%d.%d", v >> 16, (v >> 8) & 255, v & 255);
    return b;
}

struct Release {
    std::string tag;
    int version = -1;
    std::vector<std::pair<std::string, std::string>> files;  // name, SHA-256 (64 hex digits; "" when GitHub gave none)
};

// A JSON string's value after "KEY": from AT; "" when there is none
std::string jsonString(const std::string& body, const char* key, size_t at, size_t* end = nullptr) {
    const std::string k = std::string("\"") + key + "\"";
    size_t p = body.find(k, at);
    if (p == std::string::npos) return "";
    p = body.find(':', p + k.size());
    if (p == std::string::npos) return "";
    p = body.find_first_not_of(" \t\r\n", p + 1);
    if (p == std::string::npos || body[p] != '"') return "";
    const size_t q = body.find('"', p + 1);
    if (q == std::string::npos) return "";
    if (end) *end = q + 1;
    return body.substr(p + 1, q - p - 1);
}

// GitHub's latest-release answer: its tag, and in "assets" each file's name and digest ("sha256:..."), in order
Release parseRelease(const std::string& body) {
    Release r;
    r.tag = jsonString(body, "tag_name", 0);
    r.version = versionOf(r.tag);
    size_t at = body.find("\"assets\"");
    if (at == std::string::npos) return r;
    for (;;) {
        size_t end = 0;
        const size_t nameAt = body.find("\"name\"", at);
        if (nameAt == std::string::npos) break;
        const std::string name = jsonString(body, "name", nameAt, &end);
        if (end == 0) break;
        const size_t next = body.find("\"name\"", end);
        const size_t digestAt = body.find("\"digest\"", end);
        std::string sha;
        if (digestAt != std::string::npos && (next == std::string::npos || digestAt < next)) {
            const std::string d = jsonString(body, "digest", digestAt);
            if (d.rfind("sha256:", 0) == 0 && d.size() == 7 + 64) sha = d.substr(7);
        }
        r.files.push_back({name, sha});
        at = end;
    }
    return r;
}

struct PluginRelease {
    std::string file, version, github, asset;
};

bool repoOk(const std::string& github) {
    const size_t slash = github.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= github.size() || github.find('/', slash + 1) != std::string::npos) return false;
    for (char c : github)
        if (!(isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.' || c == '/')) return false;
    return github.find_first_not_of("./") != std::string::npos && github.substr(0, slash).find_first_not_of('.') != std::string::npos &&
           github.substr(slash + 1).find_first_not_of('.') != std::string::npos;
}

std::string utf8(const wchar_t* w) {
    char u[1024] = "";
    WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof(u), nullptr, nullptr);
    return u;
}

// The plugins in DIR whose manifest names a version and a GitHub repo
std::vector<PluginRelease> pluginReleases(const std::wstring& dir) {
    std::vector<PluginRelease> out;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.manifest.ini").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        const std::wstring ini = dir + L"\\" + fd.cFileName;
        std::wstring asi = fd.cFileName;
        asi = asi.substr(0, asi.size() - wcslen(L".manifest.ini")) + L".asi";
        if (GetFileAttributesW((dir + L"\\" + asi).c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        auto get = [&](const wchar_t* key) {
            wchar_t w[512] = L"";
            GetPrivateProfileStringW(L"plugin", key, L"", w, 512, ini.c_str());
            return utf8(w);
        };
        PluginRelease p;
        p.file = utf8(asi.c_str()), p.version = get(L"version"), p.github = get(L"github"), p.asset = get(L"asset");
        if (versionOf(p.version) >= 0 && repoOk(p.github)) out.push_back(p);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return out;
}

// The release file for a plugin: the first whose name starts with its asset and isn't a .sha256; null for none
const std::pair<std::string, std::string>* releaseFile(const Release& r, const std::string& asset) {
    for (const auto& f : r.files) {
        const bool sum = f.first.size() > 7 && f.first.compare(f.first.size() - 7, 7, ".sha256") == 0;
        if (!sum && f.first.rfind(asset, 0) == 0) return &f;
    }
    return nullptr;
}

std::wstring iniPath() { return vhDir() + L"\\ViceHook.ini"; }

std::atomic<int> g_state{-2};  // -2 not read yet, -1 unanswered, 0 off, 1 on
std::atomic<int> g_status{0};  // 0 no pass yet, 1 running, 2 done
std::atomic<int> g_requests{0};
std::atomic<bool> g_notified{false};
ULONGLONG g_lastPass;
std::mutex g_lock;
std::vector<VhUpdate> g_list;

bool selftestRun() {  // a ViceHookTest plugin is loaded: the answers come from files, unless [updates] fixtures=0 (the one run that asks GitHub for real)
    if (GetPrivateProfileIntW(L"updates", L"fixtures", 1, iniPath().c_str()) == 0) return false;
    for (int i = 0;; i++) {
        char name[128] = "";
        if (getPluginInfo(i, name, sizeof(name), nullptr) < 0) return false;
        if (!_strnicmp(name, "ViceHookTest", 12)) return true;
    }
}

// GitHub's answer to GET /repos/REPO/releases/latest ("" for none: offline, no such repo, a timeout)
std::string githubLatest(const std::string& repo) {
    g_requests++;
    std::string body;
    if (selftestRun()) {
        std::string name = repo;
        for (char& c : name)
            if (c == '/') c = '-';
        const std::wstring path = vhDir() + L"\\updates-fixture\\" + std::wstring(name.begin(), name.end()) + L".json";
        if (FILE* f = _wfsopen(path.c_str(), L"rb", _SH_DENYNO)) {
            char b[4096];
            for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0 && body.size() < (512u << 10);) body.append(b, n);
            fclose(f);
            vhLog("update check: %s answered from the self-test's file, not GitHub", repo.c_str());
            return body;
        }
        vhLog("update check: no self-test file for %s: no answer, and a self-test run never goes online", repo.c_str());
        return "";
    }
    const std::wstring path = L"/repos/" + std::wstring(repo.begin(), repo.end()) + L"/releases/latest";
    HINTERNET s = WinHttpOpen(L"ViceHook", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (s) WinHttpSetTimeouts(s, 5000, 5000, 5000, 5000);
    HINTERNET c = s ? WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                    : nullptr;
    DWORD status = 0, len = sizeof(status);
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", static_cast<DWORD>(-1), nullptr, 0, 0, 0) &&
        WinHttpReceiveResponse(r, nullptr) &&
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX) &&
        status == 200) {
        char b[4096];
        DWORD n = 0;
        while (body.size() < (512u << 10) && WinHttpReadData(r, b, sizeof(b), &n) && n) body.append(b, n);
    }
    for (HINTERNET h : {r, c, s})
        if (h) WinHttpCloseHandle(h);
    return body;
}

void put(char* dst, size_t cap, const std::string& s) {
    strncpy_s(dst, cap, s.c_str(), _TRUNCATE);
}

std::string tagUrl(const std::string& repo, const std::string& tag) {
    std::string t;
    for (char c : tag)
        if (isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '-' || c == '_' || c == '+') t += c;
    return "https://github.com/" + repo + "/releases" + (t.empty() ? "" : "/tag/" + t);
}

VhUpdate entry(const std::string& name, const std::string& repo, const std::string& current, const Release& r, const std::string& asset) {
    VhUpdate u{};
    put(u.name, sizeof(u.name), name);
    put(u.current, sizeof(u.current), current);
    put(u.latest, sizeof(u.latest), r.tag);
    u.answered = r.version >= 0;
    u.newer = r.version > versionOf(current);
    const auto* f = asset.empty() ? (r.files.empty() ? nullptr : &r.files[0]) : releaseFile(r, asset);
    if (f) put(u.file, sizeof(u.file), f->first), put(u.sha256, sizeof(u.sha256), f->second);
    put(u.url, sizeof(u.url), tagUrl(repo, r.tag));
    return u;
}

DWORD WINAPI passThread(void*) {
    std::vector<VhUpdate> found;
    const uint32_t mine = getHookVersion();
    {
        const Release r = parseRelease(githubLatest("0x000NULL/vicehook"));
        // ViceHook's own release files start with "ViceHook-" (the zip); the first file otherwise
        Release own = r;
        for (size_t i = 0; i < own.files.size(); i++)
            if (own.files[i].first.rfind("ViceHook-", 0) == 0 && own.files[i].first.size() > 7 &&
                own.files[i].first.compare(own.files[i].first.size() - 7, 7, ".sha256") != 0) {
                std::swap(own.files[0], own.files[i]);
                break;
            }
        found.push_back(entry("ViceHook", "0x000NULL/vicehook", versionText(static_cast<int>(mine)), own, ""));
    }
    for (const PluginRelease& p : pluginReleases(vhDir()))
        found.push_back(entry(p.file, p.github, p.version, parseRelease(githubLatest(p.github)), p.asset));
    for (const VhUpdate& u : found) {
        if (!u.answered) vhLog("update check: no answer from GitHub for %s", u.name);
        else if (u.newer) vhLog("update check: %s %s is out (this is %s): %s sha256 %s", u.name, u.latest, u.current, u.file[0] ? u.file : "no release file",
                                u.sha256[0] ? u.sha256 : "unknown");
        else vhLog("update check: %s %s is the latest", u.name, u.current);
    }
    {
        std::lock_guard<std::mutex> lock(g_lock);
        g_list = found;
    }
    g_status = 2;
    return 0;
}

int readState() {
    int s = g_state;
    if (s != -2) return s;
    s = static_cast<int>(GetPrivateProfileIntW(L"updates", L"check", -1, iniPath().c_str()));
    if (s != 0 && s != 1) s = -1;
    if (s == -1) {  // ViceMenu's answer from before this moved here, taken over once
        const int old = static_cast<int>(GetPrivateProfileIntW(L"menu", L"checkUpdates", -1, (vhDir() + L"\\ViceMenu.ini").c_str()));
        if (old == 0 || old == 1) {
            s = old;
            WritePrivateProfileStringW(L"updates", L"check", old ? L"1" : L"0", iniPath().c_str());
            vhLog("update check: taking over ViceMenu's answer (%s) into ViceHook.ini [updates] check", old ? "yes" : "no");
        }
    }
    g_state = s;
    return s;
}

}  // namespace

// 1: the player said yes, 0: no, -1: not asked yet (ViceHook.ini [updates] check). Any thread. Newer than 0.20.0.
VH_API int updatesState() { return readState(); }

// Records the player's answer in ViceHook.ini. A yes is what lets ViceHook go online, so a menu calls this only from the
// player's own choice. Any thread. Newer than 0.20.0.
VH_API void updatesAnswer(BOOL yes) {
    WritePrivateProfileStringW(L"updates", L"check", yes ? L"1" : L"0", iniPath().c_str());
    g_state = yes ? 1 : 0;
    vhLog("update check: the answer is %s (ViceHook.ini [updates] check)", yes ? "yes" : "no");
}

// Starts a pass: one request each for ViceHook and every plugin whose manifest names a repo. FALSE when the answer isn't
// yes, a pass is running, or the last one was under a minute ago (the self-test's file answers aren't limited). The check
// also runs by itself once per start when the answer is yes. Any thread. Newer than 0.20.0.
VH_API BOOL updatesCheck() {
    if (readState() != 1 || g_status == 1) return FALSE;
    const ULONGLONG now = GetTickCount64();
    if (g_lastPass && now - g_lastPass < 60000 && !selftestRun()) return FALSE;
    g_lastPass = now;
    g_status = 1;
    g_notified = false;
    vhLog("update check: asking GitHub for the latest release of ViceHook and of each plugin that names one");
    HANDLE t = CreateThread(nullptr, 0, passThread, nullptr, 0, nullptr);
    if (!t) return g_status = g_lastPass ? 2 : 0, FALSE;
    CloseHandle(t);
    return TRUE;
}

// 0: no pass yet (or the check is off), 1: running, 2: done; *REQUESTS is how many requests ViceHook has made since it
// started (none while the check is off). Any thread. Newer than 0.20.0.
VH_API int updatesStatus(int* requests) {
    if (requests) *requests = g_requests;
    return g_status;
}

// What the last pass found: ViceHook first, then each plugin that names a repo, newer or not (VhUpdate.newer); returns
// how many (call with cap 0 to count). Any thread. Newer than 0.20.0.
VH_API int updatesList(VhUpdate* out, int cap) {
    std::lock_guard<std::mutex> lock(g_lock);
    const int n = static_cast<int>(g_list.size());
    for (int i = 0; out && i < cap && i < n; i++) out[i] = g_list[i];
    return n;
}

// Each frame, from core's tick: with the answer yes, the first pass about 15 s in (unless a menu started one); when a pass is
// done, one notice
void updatesTick() {
    static ULONGLONG first;
    if (!first) first = GetTickCount64();
    if (GetTickCount64() - first < 15000 || readState() != 1) return;
    if (g_status == 0 && !g_lastPass) updatesCheck();
    if (g_status == 2 && !g_notified.exchange(true)) {
        std::lock_guard<std::mutex> lock(g_lock);
        int plugins = 0;
        for (const VhUpdate& u : g_list) {
            if (!u.newer) continue;
            if (!strcmp(u.name, "ViceHook")) {
                char msg[200];
                snprintf(msg, sizeof(msg), "ViceHook %s is out (this is %s): github.com/0x000NULL/vicehook/releases", u.latest, u.current);
                showNotification(msg);
            } else plugins++;
        }
        if (plugins) {
            char msg[100];
            snprintf(msg, sizeof(msg), "Updates for %d plugin%s: see the menu's updates page", plugins, plugins > 1 ? "s" : "");
            showNotification(msg);
        }
    }
}
