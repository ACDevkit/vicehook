// The support bundle (B35): one zip with what a bug report needs, written next to ViceHook.dll. Nothing is sent anywhere.
// In it: info.txt (versions, layer, runner, plugins, resolved patterns), mods.txt (every file under the mods folder with
// its size, date and file version), the logs (the last part of each), the crash report if there is one, and the settings
// files. A text file has the Windows user's profile folder written as %USERPROFILE%. Stored, not compressed: the writer is
// small and the logs are cut to a few MB.
#define VICEHOOK_BUILDING
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "../sdk/inc/main.h"
#include "core.h"

#pragma comment(lib, "version.lib")

namespace {

constexpr size_t kLogTail = 4u << 20;     // the last 4 MB of a log
constexpr size_t kSmallTail = 1u << 20;   // of the others, and of a crash report
constexpr size_t kIniMax = 1u << 20;      // a settings file bigger than this is left out
constexpr size_t kListLines = 2000;       // lines of mods.txt

std::string utf8(const std::wstring& w) {
    if (w.empty()) return "";
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

uint32_t crc32(const std::string& s) {
    static uint32_t table[256];
    static bool made = false;
    if (!made) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
            table[i] = c;
        }
        made = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (unsigned char b : s) c = table[(c ^ b) & 0xFF] ^ (c >> 8);
    return ~c;
}

void put16(std::string& o, uint16_t v) { o.push_back(static_cast<char>(v)), o.push_back(static_cast<char>(v >> 8)); }
void put32(std::string& o, uint32_t v) { put16(o, static_cast<uint16_t>(v)), put16(o, static_cast<uint16_t>(v >> 16)); }

// A zip of stored files, built in memory (no ZIP64: the files are cut to a few MB, so it stays far under 4 GB)
struct Zip {
    std::string body, central;
    uint16_t count = 0;
    uint16_t dosTime = 0, dosDate = 0;
    Zip() {
        SYSTEMTIME st;
        GetLocalTime(&st);
        dosTime = static_cast<uint16_t>(st.wHour << 11 | st.wMinute << 5 | st.wSecond / 2);
        dosDate = static_cast<uint16_t>((st.wYear - 1980) << 9 | st.wMonth << 5 | st.wDay);
    }
    void add(const std::string& name, const std::string& data) {
        const uint32_t crc = crc32(data), size = static_cast<uint32_t>(data.size()), at = static_cast<uint32_t>(body.size());
        put32(body, 0x04034B50), put16(body, 20), put16(body, 0x0800), put16(body, 0), put16(body, dosTime), put16(body, dosDate);
        put32(body, crc), put32(body, size), put32(body, size), put16(body, static_cast<uint16_t>(name.size())), put16(body, 0);
        body += name;
        body += data;
        put32(central, 0x02014B50), put16(central, 20), put16(central, 20), put16(central, 0x0800), put16(central, 0);
        put16(central, dosTime), put16(central, dosDate), put32(central, crc), put32(central, size), put32(central, size);
        put16(central, static_cast<uint16_t>(name.size())), put16(central, 0), put16(central, 0), put16(central, 0), put16(central, 0);
        put32(central, 0), put32(central, at);
        central += name;
        count++;
    }
    std::string finish() const {
        std::string o = body + central;
        put32(o, 0x06054B50), put16(o, 0), put16(o, 0), put16(o, count), put16(o, count);
        put32(o, static_cast<uint32_t>(central.size())), put32(o, static_cast<uint32_t>(body.size())), put16(o, 0);
        return o;
    }
};

// The last TAIL bytes of a file (all of it when it is smaller); false when it can't be read. A shared read: the game
// has its log open.
bool readTail(const std::wstring& path, size_t tail, std::string* out, bool* cut = nullptr) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(f, &size);
    const uint64_t take = std::min<uint64_t>(static_cast<uint64_t>(size.QuadPart), tail);
    if (cut) *cut = static_cast<uint64_t>(size.QuadPart) > take;
    LARGE_INTEGER at;
    at.QuadPart = size.QuadPart - static_cast<LONGLONG>(take);
    SetFilePointerEx(f, at, nullptr, FILE_BEGIN);
    out->assign(static_cast<size_t>(take), '\0');
    DWORD got = 0;
    const bool ok = ReadFile(f, out->data(), static_cast<DWORD>(take), &got, nullptr) != 0;
    CloseHandle(f);
    out->resize(got);
    return ok;
}

// The profile folder of the Windows user, written as %USERPROFILE%, in either slash and any case
std::string redact(std::string text) {
    wchar_t prof[MAX_PATH] = L"";
    if (!GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH)) return text;
    std::string back = utf8(prof), fwd = back;
    std::replace(fwd.begin(), fwd.end(), '\\', '/');
    for (const std::string& needle : {back, fwd}) {
        if (needle.size() < 4) continue;
        for (size_t i = 0; i + needle.size() <= text.size();) {
            if (_strnicmp(text.c_str() + i, needle.c_str(), needle.size()) == 0) {
                text.replace(i, needle.size(), "%USERPROFILE%");
                i += 13;
            } else {
                i++;
            }
        }
    }
    return text;
}

std::string fileVersion(const std::wstring& path) {
    DWORD ignored = 0;
    const DWORD n = GetFileVersionInfoSizeW(path.c_str(), &ignored);
    if (!n) return "";
    std::vector<char> data(n);
    if (!GetFileVersionInfoW(path.c_str(), 0, n, data.data())) return "";
    VS_FIXEDFILEINFO* v = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&v), &len) || !v || len < sizeof(*v)) return "";
    char b[48];
    snprintf(b, sizeof(b), "%u.%u.%u.%u", HIWORD(v->dwFileVersionMS), LOWORD(v->dwFileVersionMS), HIWORD(v->dwFileVersionLS), LOWORD(v->dwFileVersionLS));
    return b;
}

// Every file under DIR (up to 3 folders deep, kListLines lines), as "path  size  date  [version]"
void listFiles(const std::wstring& root, const std::wstring& dir, int depth, std::string* out, size_t* lines) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((root + dir + L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    std::vector<WIN32_FIND_DATAW> all;
    do {
        if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) all.push_back(fd);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    std::sort(all.begin(), all.end(), [](const WIN32_FIND_DATAW& a, const WIN32_FIND_DATAW& b) { return _wcsicmp(a.cFileName, b.cFileName) < 0; });
    for (const auto& e : all) {
        if (*lines >= kListLines) return void(*out += "(more files than the list holds)\n");
        const std::wstring rel = dir + e.cFileName;
        if (e.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            *out += utf8(rel) + "\\\n", ++*lines;
            if (depth < 3) listFiles(root, rel + L"\\", depth + 1, out, lines);
            continue;
        }
        SYSTEMTIME st;
        FileTimeToSystemTime(&e.ftLastWriteTime, &st);
        char b[160];
        snprintf(b, sizeof(b), "  %llu  %04d-%02d-%02d %02d:%02d", (static_cast<uint64_t>(e.nFileSizeHigh) << 32) | e.nFileSizeLow, st.wYear, st.wMonth, st.wDay,
                 st.wHour, st.wMinute);
        std::string line = utf8(rel) + b;
        const size_t dot = rel.rfind(L'.');
        if (dot != std::wstring::npos && (!_wcsicmp(rel.c_str() + dot, L".dll") || !_wcsicmp(rel.c_str() + dot, L".asi") || !_wcsicmp(rel.c_str() + dot, L".exe"))) {
            const std::string v = fileVersion(root + rel);
            if (!v.empty()) line += "  version " + v;
        }
        *out += line + "\n", ++*lines;
    }
}

const char* windowsRunner() {
    if (GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) return "Wine or Proton";
    return "Windows";
}

std::string infoText() {
    char b[2048];
    std::string o = "ViceHook support bundle\n";
    SYSTEMTIME st;
    GetLocalTime(&st);
    snprintf(b, sizeof(b), "made: %04d-%02d-%02d %02d:%02d:%02d (local time)\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    o += b;
    char build[256] = "", game[256] = "", layer[512] = "";
    getHookBuild(build, sizeof(build)), getGameBuildName(game, sizeof(game)), getLayerName(layer, sizeof(layer));
    snprintf(b, sizeof(b), "ViceHook: %u.%u.%u, build %s\n", (getHookVersion() >> 16) & 0xFF, (getHookVersion() >> 8) & 0xFF, getHookVersion() & 0xFF, build);
    o += b;
    snprintf(b, sizeof(b), "game: %s (executable timestamp %u)\n", game, getGameVersion());
    o += b;
    o += std::string("layer: ") + layer + "\n";
    o += std::string("runner: ") + windowsRunner();
    if (FARPROC wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version")) {
        const auto get = reinterpret_cast<const char*(__cdecl*)()>(wine);
        o += std::string(" ") + get();
    }
    o += "\n";
    MEMORYSTATUSEX mem{sizeof(mem)};
    if (GlobalMemoryStatusEx(&mem)) {
        snprintf(b, sizeof(b), "memory: %llu MB RAM, %llu MB free; commit limit %llu MB, %llu MB free\n", mem.ullTotalPhys >> 20, mem.ullAvailPhys >> 20,
                 mem.ullTotalPageFile >> 20, mem.ullAvailPageFile >> 20);
        o += b;
    }
    snprintf(b, sizeof(b), "natives bound: %d\n", getNativeCount());
    o += b;
    o += "\nplugins (the .asi files of the last load; the Windows error that stopped one, 0 when it loaded):\n";
    for (int i = 0, n = getPluginCount(); i < n; i++) {
        char name[512];
        uint32_t error = 0;
        getPluginInfo(i, name, sizeof(name), &error);
        snprintf(b, sizeof(b), "  %s  error %u%s\n", name, error, error == VH_PLUGIN_SWITCHED_OFF ? " (switched off)" : "");
        o += b;
    }
    char patterns[8192] = "";
    getPatterns(patterns, sizeof(patterns));
    o += std::string("\nengine patterns:\n") + patterns + "\n";
    return o;
}

}  // namespace

// Writes the bundle next to ViceHook.dll; its path in *PATH, or why it failed in *WHY
bool supportBundleMake(std::string* path, std::string* why) {
    const std::wstring dir = vhDir();
    Zip zip;
    zip.add("info.txt", redact(infoText()));
    std::string listing = "files under the mods folder (size in bytes, last written, file version):\n";
    size_t lines = 0;
    listFiles(dir + L"\\", L"", 0, &listing, &lines);
    zip.add("mods.txt", redact(listing));
    // the logs, the crash report and the settings: every top-level file of these kinds, the biggest few cut to their tail
    WIN32_FIND_DATAW fd;
    std::vector<std::wstring> names;
    if (HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd); h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            const std::wstring n = fd.cFileName;
            const size_t dot = n.rfind(L'.');
            if (dot == std::wstring::npos) continue;
            const std::wstring ext = n.substr(dot);
            const bool log = !_wcsicmp(ext.c_str(), L".log"), ini = !_wcsicmp(ext.c_str(), L".ini"),
                       crash = !_wcsicmp(ext.c_str(), L".txt") && n.find(L"crash") != std::wstring::npos;
            if (log || ini || crash) names.push_back(n);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    for (const std::wstring& n : names) {
        const bool main = !_wcsicmp(n.c_str(), L"ViceHook.log");
        const bool ini = n.size() > 4 && !_wcsicmp(n.c_str() + n.size() - 4, L".ini");
        std::string data;
        bool cut = false;
        if (!readTail(dir + L"\\" + n, ini ? kIniMax + 1 : (main ? kLogTail : kSmallTail), &data, &cut)) continue;
        if (ini && cut) continue;  // a settings file that big isn't one
        if (!ini && cut) data = "(the start of this file is left out: the last part follows)\n" + data;
        zip.add(utf8(n), redact(std::move(data)));
    }
    const std::string bytes = zip.finish();
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t name[96];
    swprintf(name, 96, L"\\ViceHook-support-%04d%02d%02d-%02d%02d%02d.zip", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    const std::wstring out = dir + name, tmp = out + L".part";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return *why = "the zip can't be written in ViceHook's folder", false;
    DWORD wrote = 0;
    const bool ok = WriteFile(f, bytes.data(), static_cast<DWORD>(bytes.size()), &wrote, nullptr) && wrote == bytes.size();
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(), out.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp.c_str());
        return *why = "the zip can't be written in ViceHook's folder", false;
    }
    *path = utf8(out);
    vhLog("supportBundle: %s, %zu files, %zu bytes", path->c_str(), static_cast<size_t>(zip.count), bytes.size());
    return true;
}

VH_API BOOL supportBundle(char* outPath, int cap) {
    std::string path, why;
    const bool ok = supportBundleMake(&path, &why);
    if (!ok) vhLog("supportBundle: %s", why.c_str());
    if (outPath && cap > 0) snprintf(outPath, static_cast<size_t>(cap), "%s", ok ? path.c_str() : "");
    return ok ? TRUE : FALSE;
}
