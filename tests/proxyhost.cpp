// Run by loadertest beside one of ViceHook's proxy loaders: proxyhost.exe <name> <system|next> <0|1 ViceHook.dll>
// Loads <name>.dll from its own folder, calls one export of it and checks the answer came from the system's DLL or
// from <name>.next.dll; with a ViceHook.dll in mods\, checks the proxy loaded it. Exit code: checks that failed.
#include <windows.h>
#include <dxgi.h>

#include <cstdio>
#include <string>

namespace {
int g_failed;
void expect(bool ok, const char* what) {
    printf("  %s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 4) return 99;
    const std::wstring name = argv[1];
    const bool chained = !wcscmp(argv[2], L"next"), hook = !wcscmp(argv[3], L"1");
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring dir(self);
    dir = dir.substr(0, dir.find_last_of(L'\\'));
    HMODULE p = LoadLibraryW((dir + L"\\" + name + L".dll").c_str());
    expect(p != nullptr, "the proxy loads");
    if (!p) return g_failed;
    wchar_t to[64] = L"";
    auto where = reinterpret_cast<int (*)(wchar_t*, int)>(GetProcAddress(p, "vhProxyNext"));
    if (where) where(to, 64);
    expect(where && !wcscmp(to, chained ? L"next" : L"system"), chained ? "it hands calls to <name>.next.dll" : "it hands calls to the system's DLL");
    const DWORD want = chained ? 4242 : 0;
    char what[160];
    if (name == L"version") {
        DWORD h = 0;
        auto f = reinterpret_cast<DWORD(WINAPI*)(LPCWSTR, DWORD*)>(GetProcAddress(p, "GetFileVersionInfoSizeW"));
        const DWORD r = f ? f(L"C:\\Windows\\System32\\kernel32.dll", &h) : 0;
        snprintf(what, sizeof(what), "GetFileVersionInfoSizeW through it answers %lu", r);
        expect(chained ? r == want : r > 100, what);
        auto q = reinterpret_cast<BOOL(WINAPI*)(LPCVOID, LPCWSTR, LPVOID*, PUINT)>(GetProcAddress(p, "VerQueryValueW"));
        if (chained) expect(q && q(nullptr, nullptr, nullptr, nullptr) == 0, "an export the earlier proxy lacks answers 0");
    } else if (name == L"winmm") {
        auto f = reinterpret_cast<DWORD(WINAPI*)()>(GetProcAddress(p, "timeGetTime"));
        const DWORD r = f ? f() : 0;
        snprintf(what, sizeof(what), "timeGetTime through it answers %lu", r);
        expect(chained ? r == want : r > 0 && r != 4242, what);
    } else if (name == L"dinput8") {
        auto f = reinterpret_cast<void*(WINAPI*)()>(GetProcAddress(p, "GetdfDIJoystick"));
        void* r = f ? f() : nullptr;
        expect(chained ? r == reinterpret_cast<void*>(static_cast<uintptr_t>(4242)) : r && r != reinterpret_cast<void*>(4242),
               "GetdfDIJoystick through it answers the right DLL's");
    } else if (name == L"dxgi") {
        auto f = reinterpret_cast<HRESULT(WINAPI*)(REFIID, void**)>(GetProcAddress(p, "CreateDXGIFactory1"));
        void* factory = nullptr;
        const HRESULT r = f ? f(__uuidof(IDXGIFactory1), &factory) : E_FAIL;
        snprintf(what, sizeof(what), "CreateDXGIFactory1 through it answers 0x%08lX", static_cast<unsigned long>(r));
        expect(chained ? r == 4242 : r == S_OK && factory, what);
        if (factory) static_cast<IUnknown*>(factory)->Release();
    }
    bool loaded = false;
    for (int i = 0; i < 50 && !(loaded = GetModuleHandleW(L"ViceHook.dll") != nullptr); i++) Sleep(100);
    expect(hook ? loaded : !loaded, hook ? "it loaded mods\\ViceHook.dll" : "no ViceHook.dll is loaded when there is none");
    return g_failed;
}
