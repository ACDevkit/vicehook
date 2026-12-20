// vhsim: runs a ViceHook plugin with no game, against the stand-in ViceHook.dll beside it (vhsim.cpp), and checks
// what it did. The steps run in order; then each --expect must match a line of the transcript.
//   vhsim PLUGIN.asi [--ticks N] [--result NATIVE=V[,V...]] [--select "PAGE/ITEM"] [--key F7|0x76]
//                    [--expect TEXT] [--expect-not TEXT] [--quiet]
// NATIVE is a native's name ("ENTITY::GET_ENTITY_MAX_HEALTH" or "GET_ENTITY_MAX_HEALTH") or 0x id; a value with a dot
// is a float ("--result GET_ENTITY_COORDS=1.5,2.0,30.0" fills a Vector3's three cells). The plugin's
// scripts run 3 ticks after it loads, and a tick after each --select or --key. The transcript has a line for each
// native call ("native ENTITY::SET_ENTITY_HEALTH(0, 0, 200, ...)", every argument as a 64-bit integer), menu page and
// item, notification ("toast: ..."), log line ("log: ...") and other export the plugin called ("called ...").
// Exit 0 when every --expect held, 1 when one didn't, 2 for a bad command line or a plugin that didn't load.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using Tick = void (*)();
using Result = void (*)(uint64_t, const uint64_t*, int);
using NativeId = uint64_t (*)(const char*);
using Select = BOOL (*)(const char*);
using Key = void (*)(int);
using Lines = int (*)();
using Line = const char* (*)(int);
using Unload = void (*)();

int keyOf(const char* s) {
    if ((s[0] == 'F' || s[0] == 'f') && atoi(s + 1) >= 1 && atoi(s + 1) <= 24) return VK_F1 + atoi(s + 1) - 1;
    if (strlen(s) == 1 && isalnum(static_cast<unsigned char>(s[0]))) return toupper(static_cast<unsigned char>(s[0]));
    return static_cast<int>(strtol(s, nullptr, 0));
}

int main(int argc, char** argv) {
    if (argc < 2 || argv[1][0] == '-') {
        fprintf(stderr, "usage: vhsim PLUGIN.asi [--ticks N] [--result NATIVE=V[,V...]] [--select \"PAGE/ITEM\"] [--key F7]\n"
                        "             [--expect TEXT] [--expect-not TEXT] [--quiet]\n");
        return 2;
    }
    char me[MAX_PATH];
    GetModuleFileNameA(nullptr, me, MAX_PATH);
    std::string dir(me, strrchr(me, '\\'));
    HMODULE vh = LoadLibraryA((dir + "\\ViceHook.dll").c_str());
    auto tick = vh ? reinterpret_cast<Tick>(GetProcAddress(vh, "sim_tick")) : nullptr;
    if (!tick) { fprintf(stderr, "vhsim: no simulator ViceHook.dll beside vhsim.exe\n"); return 2; }
    auto result = reinterpret_cast<Result>(GetProcAddress(vh, "sim_result"));
    auto nativeId = reinterpret_cast<NativeId>(GetProcAddress(vh, "sim_native_id"));
    auto select = reinterpret_cast<Select>(GetProcAddress(vh, "sim_select"));
    auto key = reinterpret_cast<Key>(GetProcAddress(vh, "sim_key"));
    auto lines = reinterpret_cast<Lines>(GetProcAddress(vh, "sim_lines"));
    auto line = reinterpret_cast<Line>(GetProcAddress(vh, "sim_line"));
    auto unload = reinterpret_cast<Unload>(GetProcAddress(vh, "sim_unload"));

    // The results first: a plugin's script may call those natives as soon as it runs
    for (int i = 2; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--result")) continue;
        std::string a = argv[++i];
        const size_t eq = a.find('=');
        if (eq == std::string::npos) { fprintf(stderr, "vhsim: --result NATIVE=VALUE\n"); return 2; }
        const std::string name = a.substr(0, eq);
        const uint64_t id = name.rfind("0x", 0) == 0 ? strtoull(name.c_str(), nullptr, 16) : nativeId(name.c_str());
        if (!id) { fprintf(stderr, "vhsim: no native %s\n", name.c_str()); return 2; }
        std::vector<uint64_t> cells;
        for (const char* p = a.c_str() + eq + 1; *p;) {
            char* end;
            const size_t len = strcspn(p, ",");
            if (memchr(p, '.', len)) {  // a float, as a native gives one: its bits in the low half of the cell
                const float f = strtof(p, &end);
                uint32_t bits;
                memcpy(&bits, &f, 4);
                cells.push_back(bits);
            } else {
                cells.push_back(static_cast<uint64_t>(_strtoi64(p, &end, 0)));
            }
            if (end != p + len) { fprintf(stderr, "vhsim: bad value in --result %s\n", a.c_str()); return 2; }
            p = p[len] ? p + len + 1 : p + len;
        }
        result(id, cells.data(), static_cast<int>(cells.size()));
    }

    HMODULE plugin = LoadLibraryA(argv[1]);
    if (!plugin) { fprintf(stderr, "vhsim: %s didn't load (Windows error %lu)\n", argv[1], GetLastError()); return 2; }
    for (int t = 0; t < 3; t++) tick();

    std::vector<std::pair<bool, std::string>> expects;
    bool quiet = false;
    for (int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        const char* v = i + 1 < argc ? argv[i + 1] : nullptr;
        if (a == "--quiet") { quiet = true; continue; }
        if (!v) { fprintf(stderr, "vhsim: %s needs a value\n", a.c_str()); return 2; }
        i++;
        if (a == "--result") continue;
        if (a == "--ticks") { for (int t = atoi(v); t > 0; t--) tick(); }
        else if (a == "--select") {
            if (!select(v)) { fprintf(stderr, "vhsim: the plugin has no menu item \"%s\"\n", v); return 1; }
            tick();
        } else if (a == "--key") key(keyOf(v));
        else if (a == "--expect") expects.push_back({true, v});
        else if (a == "--expect-not") expects.push_back({false, v});
        else { fprintf(stderr, "vhsim: what is %s?\n", a.c_str()); return 2; }
    }

    const int n = lines();
    if (!quiet)
        for (int i = 0; i < n; i++) printf("  %s\n", line(i));
    int failed = 0;
    for (auto& [want, text] : expects) {
        bool found = false;
        for (int i = 0; i < n && !found; i++) found = strstr(line(i), text.c_str()) != nullptr;
        const bool ok = found == want;
        printf("%s %s \"%s\"\n", ok ? "pass" : "FAIL", want ? "expect" : "expect-not", text.c_str());
        failed += !ok;
    }
    unload();
    printf(failed ? "FAIL: %d of %zu\n" : "PASS: %zu of %zu\n", failed ? failed : expects.size(), expects.size());
    return failed ? 1 : 0;
}
