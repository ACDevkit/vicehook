// ViceHook.NET.asi without the game: build/Release/nettest.exe (needs the .NET 8 runtime, as players do).
// Puts netvh.dll (a stand-in, as ViceHook.dll), ViceHook.NET.asi and dotnet\ (the published managed half) into
// %TEMP%\vh-net with three scripts: one that calls natives and spawns a car, one that doesn't compile and one that
// throws. Runs frames until they have run, changes a script and waits for it to start again, then unloads.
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

const char* kHello = R"(using ViceHook;
public class Hello : Script
{
    int frames;
    public override void Tick()
    {
        if (++frames != 3) return;
        Function.Call(Hash.SET_CLOCK_TIME, 12, 0, 0, false);
        var at = Game.Player.Position + new Vector3(0, 5, 0);
        var car = World.CreateVehicle(new Model("banshee"), at, 0f);
        Log.Write($"MSG: model {new Model("banshee")} car {(car == null ? "none" : car.A + "," + car.B)}");
    }
}
)";
const char* kBad = "using ViceHook;\npublic class Bad : Script\n{\n    public override void Tick() { int x = }\n}\n";
const char* kThrow = "using ViceHook;\npublic class Thrower : Script\n{\n    public override void Tick()\n    {\n        throw new System.Exception(\"on purpose\");\n    }\n}\n";
}  // namespace

int main() {
    wchar_t exe[MAX_PATH], tmp[MAX_PATH];
    std::wstring here(exe, GetModuleFileNameW(nullptr, exe, MAX_PATH));
    here = here.substr(0, here.find_last_of(L'\\') + 1);
    GetTempPathW(MAX_PATH, tmp);
    g_dir = std::wstring(tmp) + L"vh-net";
    const std::wstring scripts = g_dir + L"\\dotnet\\scripts";
    CreateDirectoryW(g_dir.c_str(), nullptr);
    DeleteFileW((g_dir + L"\\ViceHook.log").c_str());
    copyDir(here + L"dotnet", g_dir + L"\\dotnet");
    CreateDirectoryW(scripts.c_str(), nullptr);
    std::string hello = kHello;
    write(scripts + L"\\hello.cs", hello.replace(hello.find("MSG"), 3, "hello").c_str());
    write(scripts + L"\\bad.cs", kBad);
    write(scripts + L"\\thrower.cs", kThrow);
    const bool copied = CopyFileW((here + L"netvh.dll").c_str(), (g_dir + L"\\ViceHook.dll").c_str(), FALSE) &&
                        CopyFileW((here + L"ViceHook.NET.asi").c_str(), (g_dir + L"\\ViceHook.NET.asi").c_str(), FALSE);
    expect(copied, "files copied");
    HMODULE vh = LoadLibraryW((g_dir + L"\\ViceHook.dll").c_str());
    HMODULE asi = vh ? LoadLibraryW((g_dir + L"\\ViceHook.NET.asi").c_str()) : nullptr;
    expect(asi != nullptr, "ViceHook.NET.asi loads beside ViceHook.dll");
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

    expect(frames("ViceHook.NET: hello: model", 60), "hello.cs runs: .NET started, the script compiled and ticked");
    expect(count("hello.cs: compiled, 1 script") && count("hello.cs: started Hello"), "the log says hello.cs compiled and Hello started");
    expect(count("native 0x04D21127C5AD3A60") == 1, "Function.Call(Hash.SET_CLOCK_TIME, ...) calls that native on the script fiber");
    expect(count("native 0x6471F11FF69D8A77") && count("native 0x6C660BB25792A0F9"), "Game.Player.Position: PLAYER_PED_ID, then GET_ENTITY_COORDS");
    expect(count("spawnVehicle 0x4892BE1F9E76DE37") == 1, "World.CreateVehicle(new Model(\"banshee\")) spawns by the game's key");
    expect(count("hello: model 0x4892BE1F9E76DE37 car 1,2"), "the model key and the new car come back to the script");
    expect(count("ViceHook.NET: bad.cs(4,43): error CS1525"), "a compile error names the file and line: bad.cs(4,43)");
    expect(count("bad.cs: not started ("), "the broken file isn't started");
    expect(count("Thrower.Tick failed, so it is stopped") && count("thrower.cs:line 6"), "a script that throws is stopped, named with its file and line");

    Sleep(1100);  // a newer time on the file than the first write
    std::string hello2 = kHello;
    write(scripts + L"\\hello.cs", hello2.replace(hello2.find("MSG"), 3, "hello2").c_str());
    expect(frames("ViceHook.NET: hello2: model", 30), "a changed script is compiled and started again");
    expect(count("hello.cs: started Hello") == 2, "Hello started twice, once a version");

    unload();
    readLog();
    expect(count("ViceHook.NET: scripts stopped") == 1, "a reload of the plugins stops the scripts");
    for (auto& l : g_log)
        if (l.rfind("native ", 0)) printf("  | %s\n", l.c_str());
    printf("%s: %d failed\n", g_failed ? "FAIL" : "PASS", g_failed);
    fflush(stdout);
    // .NET can't be unloaded, and its thread pool keeps the process: end it here.
    TerminateProcess(GetCurrentProcess(), g_failed ? 1 : 0);
}
