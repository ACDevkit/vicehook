// The loader (loader/xinput1_4.cpp) without a layer or the game:
//   build\Release\loadertest.exe build\loader\Release\xinput1_4.dll build\Release\fakehook_lean.dll
// Puts loaderhost.exe (from beside this exe) as host.exe in %TEMP%\vh-loadertest-<pid>\bin with the loader beside it,
// and runs it twice: with no ViceHook.dll, then with the stand-in as mods\ViceHook.dll. The host does the checks
// (tests/loaderhost.cpp). First, that no xinput1_4.dll is in this exe's folder, where the other tests would load it.
// Then each proxy loader beside the built xinput1_4.dll (version, winmm, dinput8, dxgi; loader/proxy.cpp), under
// proxyhost.exe: once with the system DLL behind it and a stand-in ViceHook.dll, once chained to proxynext.dll as
// <name>.next.dll.
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;

namespace {
int g_failed;
void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}

// Runs host.exe <mode> and returns its exit code: the number of its checks that failed (-1: it didn't finish)
int runHost(const fs::path& host, const wchar_t* mode) {
    fflush(stdout);  // its lines go to the same console, after these
    std::wstring cmd = L"\"" + host.wstring() + L"\" " + mode;
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, host.parent_path().c_str(), &si, &pi))
        return -1;
    DWORD code = static_cast<DWORD>(-1);
    if (WaitForSingleObject(pi.hProcess, 60000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 3) {
        printf("usage: loadertest.exe <built xinput1_4.dll> <fakehook_lean.dll>\n");
        return 2;
    }
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const fs::path built = fs::path(exe).parent_path();
    expect(!fs::exists(built / L"xinput1_4.dll"), "no xinput1_4.dll beside the test exes");

    const fs::path t = fs::temp_directory_path() / (L"vh-loadertest-" + std::to_wstring(GetCurrentProcessId()));
    const fs::path bin = t / L"bin", host = bin / L"host.exe";
    std::error_code e;
    fs::remove_all(t, e);
    try {
        fs::create_directories(bin / L"mods");
        fs::copy_file(built / L"loaderhost.exe", host);
        fs::copy_file(argv[1], bin / L"xinput1_4.dll");

        printf("no ViceHook.dll:\n");
        expect(runHost(host, L"none") == 0, "the host's checks with no ViceHook.dll");
        fs::copy_file(argv[2], bin / L"mods" / L"ViceHook.dll");
        printf("a stand-in mods\\ViceHook.dll:\n");
        expect(runHost(host, L"hook") == 0, "the host's checks with a ViceHook.dll");
        for (const wchar_t* name : {L"version", L"winmm", L"dinput8", L"dxgi"}) {
            const fs::path proxy = fs::path(argv[1]).parent_path() / (std::wstring(name) + L".dll");
            for (const bool chained : {false, true}) {
                const fs::path b = t / (std::wstring(name) + (chained ? L"-next" : L"-system")) / L"bin";
                fs::create_directories(b / L"mods");
                fs::copy_file(built / L"proxyhost.exe", b / L"host.exe");
                fs::copy_file(proxy, b / (std::wstring(name) + L".dll"));
                if (chained) fs::copy_file(built / L"proxynext.dll", b / (std::wstring(name) + L".next.dll"));
                else fs::copy_file(argv[2], b / L"mods" / L"ViceHook.dll");
                printf("%ls.dll, %s:\n", name, chained ? "chained to an earlier proxy" : "the system's behind it, with a ViceHook.dll");
                const std::wstring args = std::wstring(name) + (chained ? L" next 0" : L" system 1");
                expect(runHost(b / L"host.exe", args.c_str()) == 0, "the host's checks");
            }
        }
    } catch (const fs::filesystem_error& x) {
        expect(false, x.what());
    }

    if (!g_failed) fs::remove_all(t, e);
    else printf("the files are in %ls\n", t.c_str());
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
