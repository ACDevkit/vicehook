// ViceJS.asi without the game: build/Release/jstest.exe
// Puts netvh.dll (a stand-in, as ViceHook.dll) and ViceJS.asi into %TEMP%\vh-js with three scripts in js\: one that
// calls natives and spawns a car, one that doesn't compile and one that throws. Runs frames until they have run,
// changes a script and waits for it to start again, then unloads.
#include <windows.h>

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace {
int g_failed;
std::wstring g_dir;
std::vector<std::string> g_log;

void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}
void readLog() {
    g_log.clear();
    std::ifstream in((g_dir + L"\\ViceHook.log").c_str());
    for (std::string l; std::getline(in, l);) g_log.push_back(l);
}
size_t count(const std::string& part) {
    size_t n = 0;
    for (auto& l : g_log) n += l.find(part) != std::string::npos;
    return n;
}
void write(const std::wstring& path, const char* text) {
    std::ofstream(path.c_str(), std::ios::binary) << text;
}
void copyDir(const std::wstring& from, const std::wstring& to) {
    CreateDirectoryW(to.c_str(), nullptr);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((from + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
            CopyFileW((from + L"\\" + fd.cFileName).c_str(), (to + L"\\" + fd.cFileName).c_str(), FALSE);
    while (FindNextFileW(h, &fd));
    FindClose(h);
}

const char* kHello = R"(let frames = 0;
vh.onTick(() => {
  if (++frames !== 3) return;
  vh.native("CLOCK::SET_CLOCK_TIME", 12, 0, 0, false);
  const me = vh.native("PLAYER::PLAYER_PED_ID");
  const at = vh.native("ENTITY::GET_ENTITY_COORDS", me, false);
  const car = vh.spawnVehicle("banshee", { x: at.x, y: at.y + 5, z: at.z }, 0);
  vh.log(`MSG: key 0x${vh.modelKey("banshee").toString(16)} car ${car ? car.a + "," + car.b : "none"}`);
});
)";
const char* kBad = "let a = 1;\nlet b = 2;\nlet c = ;\n";
const char* kThrow = "vh.onTick(() => {\n  throw new Error(\"on purpose\");\n});\n";
}  // namespace

int main() {
    wchar_t exe[MAX_PATH], tmp[MAX_PATH];
    std::wstring here(exe, GetModuleFileNameW(nullptr, exe, MAX_PATH));
    here = here.substr(0, here.find_last_of(L'\\') + 1);
    GetTempPathW(MAX_PATH, tmp);
    g_dir = std::wstring(tmp) + L"vh-js";
    const std::wstring scripts = g_dir + L"\\js";
    CreateDirectoryW(g_dir.c_str(), nullptr);
    DeleteFileW((g_dir + L"\\ViceHook.log").c_str());
    CreateDirectoryW(scripts.c_str(), nullptr);
    std::string hello = kHello;
    write(scripts + L"\\hello.js", hello.replace(hello.find("MSG"), 3, "hello").c_str());
    write(scripts + L"\\bad.js", kBad);
    write(scripts + L"\\thrower.js", kThrow);
    const bool copied = CopyFileW((here + L"netvh.dll").c_str(), (g_dir + L"\\ViceHook.dll").c_str(), FALSE) &&
                        CopyFileW((here + L"ViceJS.asi").c_str(), (g_dir + L"\\ViceJS.asi").c_str(), FALSE);
    expect(copied, "files copied");
    HMODULE vh = LoadLibraryW((g_dir + L"\\ViceHook.dll").c_str());
    HMODULE asi = vh ? LoadLibraryW((g_dir + L"\\ViceJS.asi").c_str()) : nullptr;
    expect(asi != nullptr, "ViceJS.asi loads beside ViceHook.dll");
    if (!asi) return 1;
    auto run = reinterpret_cast<void (*)()>(GetProcAddress(vh, "modsdkRun"));
    auto unload = reinterpret_cast<void (*)()>(GetProcAddress(vh, "modsdkUnload"));
    auto frames = [&](const char* until, int seconds) {
        for (ULONGLONG end = GetTickCount64() + seconds * 1000ull; GetTickCount64() < end;) {
            run();
            Sleep(20);
            readLog();
            if (count(until)) return true;
        }
        return false;
    };

    expect(frames("ViceJS: hello.js: hello: key", 30), "hello.js runs: it started and its tick ran");
    expect(count("ViceJS: hello.js: started") == 1, "the log says hello.js started");
    expect(count("native 0x04D21127C5AD3A60") == 1, "vh.native(\"CLOCK::SET_CLOCK_TIME\", ...) calls that native");
    expect(count("native 0x6471F11FF69D8A77") && count("native 0x6C660BB25792A0F9"), "PLAYER_PED_ID, then GET_ENTITY_COORDS with the entity");
    expect(count("spawnVehicle 0x4892BE1F9E76DE37") == 1, "vh.spawnVehicle(\"banshee\") spawns by the game's key");
    expect(count("hello: key 0x4892be1f9e76de37 car 1,2"), "vh.modelKey and the new car's {a, b} come back to the script");
    expect(count("ViceJS: bad.js: not started: SyntaxError") && count("bad.js:3"), "a syntax error names the file and line: bad.js:3");
    expect(count("ViceJS: thrower.js: a tick failed, so it is stopped: Error: on purpose") && count("thrower.js:2"),
           "a tick that throws is stopped, named with its file and line");

    Sleep(1100);  // a newer time on the file than the first write
    std::string hello2 = kHello;
    write(scripts + L"\\hello.js", hello2.replace(hello2.find("MSG"), 3, "hello2").c_str());
    expect(frames("ViceJS: hello.js: hello2: key", 30), "a changed script is started again");
    expect(count("ViceJS: hello.js: started") == 2, "hello.js started twice, once a version");

    unload();
    readLog();
    expect(count("ViceJS: scripts stopped") == 1, "a reload of the plugins stops the scripts");
    for (auto& l : g_log)
        if (l.rfind("native ", 0)) printf("  | %s\n", l.c_str());
    printf("%s: %d failed\n", g_failed ? "FAIL" : "PASS", g_failed);
    fflush(stdout);
    return g_failed ? 1 : 0;
}
