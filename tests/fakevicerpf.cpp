// A stand-in vicerpf.exe for rpfmodtest: prints each argument it got on a line of its own ("arg: ..."), as UTF-8, then
// for `mod list` one JSON line. FAKE_VICERPF_SLEEP (ms) makes it wait first; FAKE_VICERPF_EXIT is its exit code.
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <io.h>
#include <string>

static void out(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    fwrite(s.data(), 1, s.size(), stdout);
}

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_BINARY);  // "\n" as vicerpf prints it, not "\r\n"
    wchar_t buf[64] = {};
    if (GetEnvironmentVariableW(L"FAKE_VICERPF_SLEEP", buf, 64)) Sleep(static_cast<DWORD>(_wtoi(buf)));
    for (int i = 1; i < argc; ++i) out(L"arg: " + std::wstring(argv[i]) + L"\n");
    if (argc > 2 && std::wstring(argv[1]) == L"mod" && std::wstring(argv[2]) == L"list")
        out(L"{\"name\":\"fake-mod\",\"version\":\"1.0.0\"}\n");
    fflush(stdout);
    fprintf(stderr, "on stderr\n");
    if (GetEnvironmentVariableW(L"FAKE_VICERPF_EXIT", buf, 64)) return _wtoi(buf);
    return 0;
}
