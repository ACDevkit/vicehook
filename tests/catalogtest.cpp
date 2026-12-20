// catalogtest FAKEVICERPF.EXE: catalogGet (src/catalog.cpp) against a stand-in vicerpf.exe that writes the eight
// catalogue files (tests/fakevicerpf.cpp), in a folder of its own under %TEMP%: an unknown kind refused, 0 while the
// files are made, then each kind's JSON; names from the game's text where it has one (a stand-in textLabelGet that
// answers in German), vicerpf's name where it hasn't, none for parts; quotes kept as JSON; the cached files read on the
// next start with no vicerpf run; and a vicerpf that fails gives -1 with its reason. thumbGet (src/thumbs.cpp) against
// the stand-in's `catalog glb` (a red box): refusals, -2 then a texture of the box (the first one made is texture 0), the picture cached and read again with
// vicerpf failing, and vicerpf's own error line for a key it doesn't have.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "../src/ttpf.h"

#include <windows.h>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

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
    snprintf(out, cap, "%s", s);
}
VH_API uint32_t getGameVersion() { return 1794606036u; }
// the game's text, as a German game would give it: Kozlov Hind and the '72 Deviant have text, the second weapon none
VH_API int textLabelGet(uint32_t label, char* out, int cap) {
    const char* t = label == 0x01B42DD9u ? "Kozlov Hind (Gewehr)" : label == 0x4135760Fu ? "'72 Deviant" : label == 0x17B2EB72u ? "a part's text" : "";
    snprintf(out, cap, "%s", t);
    return static_cast<int>(strlen(t));
}

int catalogPartFits(uint64_t model, uint32_t part);
bool catalogPartValue(uint32_t part, uint32_t field, float* out);

// a stand-in for the overlay's texture store: the last picture handed over
static int g_textures = 0, g_tw = 0, g_th = 0;
static std::vector<uint32_t> g_px;
VH_API int createTextureFromPixels(const uint32_t* bgra, int width, int height) {
    g_tw = width, g_th = height, g_px.assign(bgra, bgra + static_cast<size_t>(width) * height);
    return g_textures++;  // from 0, as the overlay's are: try 1 in game showed 0 is a texture
}

static int g_fail = 0;
#define CHECK(c)                                                            \
    do {                                                                    \
        if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); ++g_fail; } \
    } while (0)

static std::string get(const char* kind) {
    int n = 0;
    for (int i = 0; i < 1000 && (n = catalogGet(kind, nullptr, 0)) == 0; i++) Sleep(10);
    if (n <= 0) return "(" + std::to_string(n) + ")";
    std::string s(n + 1, 0);
    CHECK(catalogGet(kind, s.data(), n) == n && s[0] == 0);  // too small for the 0: nothing written
    CHECK(catalogGet(kind, s.data(), n + 1) == n);
    s.resize(n);
    return s;
}

// thumbGet until it answers (not -2), at most 20 s
static int thumb(const char* kind, const char* key, int size) {
    int t = 0;
    for (int i = 0; i < 2000 && (t = thumbGet(kind, key, size)) == -2; i++) Sleep(10);
    return t;
}

static int child(const std::wstring& self, const std::wstring& fake, const std::wstring& root, const wchar_t* mode) {
    std::wstring cmd = L"\"" + self + L"\" \"" + fake + L"\" " + mode + L" \"" + root + L"\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(self.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return -1;
    WaitForSingleObject(pi.hProcess, 60000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess), CloseHandle(pi.hThread);
    return static_cast<int>(code);
}

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { printf("usage: catalogtest FAKEVICERPF.EXE\n"); return 2; }
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    const bool again = argc > 3 && !wcscmp(argv[2], L"--cached"), fails = argc > 3 && !wcscmp(argv[2], L"--fails");
    const std::wstring root = again || fails ? std::wstring(argv[3]) : std::wstring(tmp) + L"vh-catalogtest-" + std::to_wstring(GetCurrentProcessId());
    g_dir = root + L"\\mods";
    const std::wstring game = root + L"\\game";
    for (auto& d : {root, g_dir, game}) CreateDirectoryW(d.c_str(), nullptr);
    if (HANDLE h = CreateFileW((game + L"\\game_scarlett_master.exe").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        h != INVALID_HANDLE_VALUE)
        CloseHandle(h);
    const std::wstring exe = root + L"\\vicerpf.exe";
    CHECK(CopyFileW(argv[1], exe.c_str(), FALSE));
    SetEnvironmentVariableW(L"PATH", root.c_str());
    SetEnvironmentVariableW(L"LOCALAPPDATA", root.c_str());
    const std::wstring ini = g_dir + L"\\ViceHook.ini";
    WritePrivateProfileStringW(L"vicerpf", L"exe", exe.c_str(), ini.c_str());
    WritePrivateProfileStringW(L"vicerpf", L"game", game.c_str(), ini.c_str());

    if (again) {  // a new start with the files made: read from the cache, the vicerpf that would fail never run
        SetEnvironmentVariableW(L"FAKE_VICERPF_EXIT", L"1");
        const std::string w = get("weapon");
        CHECK(w.find("Kozlov Hind (Gewehr)") != std::string::npos);
        CHECK(thumb("weapon", "01b42dd9", 64) == 0 && g_tw == 64 && g_th == 64);  // from the cached picture, vicerpf not run
        return g_fail ? 1 : 0;
    }
    if (fails) {  // no files yet and vicerpf fails: -1, and why
        SetEnvironmentVariableW(L"FAKE_VICERPF_EXIT", L"1");
        CHECK(get("weapon") == "(-1)");
        char why[512] = "";
        CHECK(catalogGetError(why, sizeof(why)) > 0 && strstr(why, "couldn't write the catalogues") && strstr(why, "arg: export"));
        printf("  why: %s\n", why);
        return g_fail ? 1 : 0;
    }
    CHECK(catalogGet("weapons", nullptr, 0) == -1 && catalogGet(nullptr, nullptr, 0) == -1);
    CHECK(catalogGet("weapon", nullptr, 0) == 0);  // the first call starts vicerpf and doesn't wait for it
    const std::string w = get("weapon");
    printf("weapon: %s\n", w.c_str());
    CHECK(w == "[{\"kind\":\"weapon\",\"key\":\"01b42dd9\",\"id\":\"\",\"label\":\"01b42dd9\",\"name\":\"Kozlov Hind (Gewehr)\"},"
               "{\"kind\":\"weapon\",\"key\":\"117c38e9\",\"id\":\"\",\"label\":\"117c38e9\",\"name\":\"\"}]");
    const std::string v = get("vehicle");
    printf("vehicle: %s\n", v.c_str());
    CHECK(v == "[{\"kind\":\"vehicle\",\"key\":\"a6476a758597b199\",\"id\":\"deviant\",\"label\":\"4135760f\",\"name\":\"'72 Deviant\"}]");
    const std::string p = get("part");
    printf("part: %s\n", p.c_str());
    CHECK(p == "[{\"kind\":\"part\",\"key\":\"00022ae1\",\"id\":\"\",\"label\":\"17b2eb72\",\"name\":\"\",\"slot\":\"45080836\"},"
               "{\"kind\":\"part\",\"key\":\"3459b82d\",\"id\":\"\",\"label\":\"ed96fa1b\",\"name\":\"\",\"slot\":\"39d5e253\"}]");
    // W24: a part named by one model fits that model only; a part no model names fits any; unknown ones can't tell
    const uint64_t deviant = ttpf::name64("deviant"), banshee = ttpf::name64("banshee");
    CHECK(deviant == 0xa6476a758597b199ull);
    CHECK(catalogPartFits(deviant, 0x00022ae1) == 1 && catalogPartFits(banshee, 0x00022ae1) == 0);
    CHECK(catalogPartFits(banshee, 0x3459b82d) == 1 && catalogPartFits(banshee, 0x12345678) == -1 && catalogPartFits(0, 0x00022ae1) == -1);
    float f = -1;
    CHECK(catalogPartValue(0x3459b82d, VH_PART_RIM_SIZE, &f) && fabsf(f - 0.7f) < 1e-6f);
    CHECK(catalogPartValue(0x3459b82d, 0xAF61C6DA, &f) && f == 0.f);
    CHECK(catalogPartValue(0x3459b82d, VH_PART_WHEEL_WIDTH, &f) && fabsf(f - 0.3f) < 1e-6f);  // vicerpf names this member "width", not its hash
    CHECK(!catalogPartValue(0x3459b82d, VH_PART_WHEEL_SIZE, &f) && !catalogPartValue(0x00022ae1, VH_PART_RIM_SIZE, &f));
    CHECK(get("ped") == "[]" && get("shopitem") == "[]");
    // W19: thumbGet refuses what it can't make, then draws vicerpf's model (a red box) once and keeps it
    CHECK(thumbGet("ped", "01b42dd9", 64) == -1 && thumbGet("weapon", "01B42DD9", 64) == -1 && thumbGet("weapon", "01b42dd9", 8) == -1 &&
          thumbGet(nullptr, "01b42dd9", 64) == -1 && thumbGet("weapon", nullptr, 64) == -1);
    char refused[300] = "";
    thumbGet("ped", "01b42dd9", 64);
    CHECK(thumbGetError(refused, sizeof(refused)) > 0 && strstr(refused, "ped 01b42dd9: no pictures of that kind"));  // a reason for Lua's vh.thumb too
    CHECK(thumbGet("weapon", "01b42dd9", 64) == -2);  // the first call starts it and doesn't wait
    const int tex = thumb("weapon", "01b42dd9", 64);
    int red = 0, clear = 0;
    for (uint32_t px : g_px) red += (px >> 24) == 255 && ((px >> 16) & 255) > 100 && (px & 255) < 40, clear += px == 0;
    printf("thumb: texture %d, %dx%d, %d red and %d clear pixels\n", tex, g_tw, g_th, red, clear);
    CHECK(tex == 0 && g_tw == 64 && g_th == 64 && red > 200 && clear > 200);
    CHECK(thumbGet("weapon", "01b42dd9", 64) == 0 && g_textures == 1);  // the same texture, not made again
    const std::wstring thumbs = root + L"\\ViceHook\\cache\\thumbs\\1794606036\\";
    CHECK(GetFileAttributesW((thumbs + L"weapon-01b42dd9-64.thumb").c_str()) != INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesW((thumbs + L"weapon-01b42dd9.glb").c_str()) == INVALID_FILE_ATTRIBUTES);  // the model isn't kept
    CHECK(thumb("weapon", "ffffffff", 64) == -1);
    char twhy[300] = "";
    CHECK(thumbGetError(twhy, sizeof(twhy)) > 0 && strstr(twhy, "error: no weapon with key ffffffff"));
    printf("  thumb why: %s\n", twhy);
    const std::wstring cache = root + L"\\ViceHook\\cache\\catalog\\1794606036\\vehicle.json";
    CHECK(GetFileAttributesW(cache.c_str()) != INVALID_FILE_ATTRIBUTES);
    char why[256] = "x";
    CHECK(catalogGetError(why, sizeof(why)) == 0);
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    CHECK(child(self, argv[1], root, L"--cached") == 0);
    const std::wstring root2 = root + L"-fails";
    CreateDirectoryW(root2.c_str(), nullptr);
    CHECK(child(self, argv[1], root2, L"--fails") == 0);
    printf(g_fail ? "FAIL (%d)\n" : "PASS\n", g_fail);
    return g_fail ? 1 : 0;
}
