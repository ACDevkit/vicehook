// The crash report: when the game dies of an exception nothing handled, ViceHook-crash.txt beside ViceHook.dll names
// the module the fault was in (with the offset, so a plugin author can find the line), the plugins that were loaded
// and the last natives plugins called. Written locally; nothing is sent anywhere. The filter that was there before
// (the layer's) runs after it, so the layer's own report still comes. The game sets its own filter (Breakpad) after
// ViceHook starts and doesn't pass crashes on, so the tick takes the place back (crashReportReclaim) and calls it after.
#include <windows.h>

#include <psapi.h>

#include <cstdio>
#include <string>

#include "crash.h"

namespace {
std::wstring g_path;
std::string (*g_extra)();
LPTOP_LEVEL_EXCEPTION_FILTER g_previous;
volatile LONG g_writing;
thread_local bool t_inside;  // a filter that calls back into this one (each took the other's place) ends here

std::string moduleOf(void* address) {
    HMODULE m = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            static_cast<LPCWSTR>(address), &m) || !m)
        return "no module (code outside any DLL or EXE)";
    wchar_t name[MAX_PATH] = L"?";
    GetModuleFileNameW(m, name, MAX_PATH);
    const wchar_t* base = wcsrchr(name, L'\\') ? wcsrchr(name, L'\\') + 1 : name;
    char out[MAX_PATH * 3 + 64];
    const int n = WideCharToMultiByte(CP_UTF8, 0, base, -1, out, MAX_PATH * 3, nullptr, nullptr);
    snprintf(out + (n > 0 ? n - 1 : 0), 64, "+0x%llX",
             static_cast<unsigned long long>(static_cast<uint8_t*>(address) - reinterpret_cast<uint8_t*>(m)));
    return out;
}

LONG WINAPI onCrash(EXCEPTION_POINTERS* e) {
    if (t_inside) return EXCEPTION_CONTINUE_SEARCH;
    t_inside = true;
    if (InterlockedExchange(&g_writing, 1) == 0 && e && e->ExceptionRecord) {
        const EXCEPTION_RECORD& r = *e->ExceptionRecord;
        std::string text = "ViceHook crash report: the game stopped on an exception nothing handled.\n";
        char line[256];
        SYSTEMTIME t;
        GetLocalTime(&t);
        snprintf(line, sizeof(line), "Time: %04d-%02d-%02d %02d:%02d:%02d\nException: 0x%08lX at %p\n", t.wYear, t.wMonth,
                 t.wDay, t.wHour, t.wMinute, t.wSecond, r.ExceptionCode, r.ExceptionAddress);
        text += line;
        text += "In module: " + moduleOf(r.ExceptionAddress) + "\n";
        if (r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r.NumberParameters >= 2) {
            snprintf(line, sizeof(line), "It %s address 0x%llX\n", r.ExceptionInformation[0] == 1 ? "wrote to" :
                     r.ExceptionInformation[0] == 8 ? "ran code at" : "read from",
                     static_cast<unsigned long long>(r.ExceptionInformation[1]));
            text += line;
        }
        if (g_extra) text += g_extra();
        text += "\nPlease attach this file and ViceHook.log to a bug report. The module named above is usually the one to "
                "report it to.\n";
        if (FILE* f = _wfopen(g_path.c_str(), L"wb")) {
            fwrite(text.data(), 1, text.size(), f);
            fclose(f);
        }
    }
    const LONG r = g_previous ? g_previous(e) : EXCEPTION_CONTINUE_SEARCH;
    t_inside = false;
    return r;
}
}  // namespace

void crashReportStart(const std::wstring& path, std::string (*extra)()) {
    g_path = path;
    g_extra = extra;
    crashReportReclaim();
}

bool crashReportReclaim() {
    LPTOP_LEVEL_EXCEPTION_FILTER prev = SetUnhandledExceptionFilter(onCrash);
    if (prev == onCrash) return false;
    g_previous = prev;
    return prev != nullptr;
}
