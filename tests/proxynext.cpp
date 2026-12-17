// loadertest's stand-in for a proxy that was there first (renamed <name>.next.dll): one export of each loader's DLL,
// each answering 4242, so the host can tell its call went through ViceHook's proxy to this one.
#include <cstdint>
extern "C" __declspec(dllexport) unsigned long GetFileVersionInfoSizeW(const wchar_t*, unsigned long*) { return 4242; }
extern "C" __declspec(dllexport) unsigned long timeGetTime() { return 4242; }
extern "C" __declspec(dllexport) void* GetdfDIJoystick() { return reinterpret_cast<void*>(static_cast<uintptr_t>(4242)); }
extern "C" __declspec(dllexport) long CreateDXGIFactory1(const void*, void** out) { return *out = nullptr, 4242; }
