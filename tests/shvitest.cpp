// Offline check of the ScriptHook VI plugin host (src/shvihost.cpp), no game: loads shvistub.asi, a plugin built
// against the MIT header for that interface that calls every function of the table, runs a few ticks and reads what
// it got back. This exe stands in for the game image, and a made-up native 0x1234 adds its two arguments.
//   shvitest.exe <shvistub.asi>
#include "../src/core.cpp"

namespace {
int g_failed;
void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}
void fakeAdd(NativeContext* c) { c->ret[0] = c->args[0] + c->args[1]; }
void fakePed(NativeContext* c) { c->ret[0] = 77; }
__declspec(noinline) int addTen(int x) {
    volatile int ten = 10;
    return x + ten;
}
bool has(const std::string& report, const char* line) { return report.find(std::string(line) + "\n") != std::string::npos; }
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return fprintf(stderr, "usage: shvitest <shvistub.asi>\n"), 2;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_dir = std::wstring(tmp) + L"vh-shvitest-mods";
    CreateDirectoryW(g_dir.c_str(), nullptr);
    expect(CopyFileW(argv[1], (g_dir + L"\\shvistub.asi").c_str(), FALSE) != 0, "the stub plugin placed in the mods folder");
    expect(MH_Initialize() == MH_OK, "MinHook");
    indexTable();
    g_tickThread = GetCurrentThreadId();
    g_base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    g_build = 1794606036;
    g_natives[0x1234] = reinterpret_cast<void*>(&fakeAdd);
    g_natives[kPlayerPedId] = reinterpret_cast<void*>(&fakePed);
    SetEnvironmentVariableA("SHVI_STUB_UNLOAD", nullptr);

    expect(loadPlugins() == 1, "the stub loads");
    const HMODULE m = g_plugins.empty() ? nullptr : g_plugins[0].module;
    if (!m) return 1;
    auto report = reinterpret_cast<const char* (*)(int*, int*)>(GetProcAddress(m, "shvi_stub_report"));
    auto target = reinterpret_cast<void (*)(uint64_t)>(GetProcAddress(m, "shvi_stub_target"));
    int (*volatile call)(int) = addTen;
    target(reinterpret_cast<uint64_t>(&addTen));
    for (int i = 0; i < 3; i++) runScripts();
    const int hooked = call(1);
    for (KeyboardHandler k : g_keyboard) k('S', 1, 0, FALSE, FALSE, FALSE, FALSE);
    int ticks = 0, script = 0;
    const std::string r = report(&ticks, &script);
    printf("%s", r.c_str());

    expect(has(r, "abi=114") && has(r, "game_build=1794606036") && has(r, "game_name=1") && has(r, "is_blocked=0"),
           "the table is ABI 1.14; game_build, game_name and is_blocked");
    expect(has(r, "script_register=0") && has(r, "tick_register=0") && has(r, "keyboard_register=0") && script == 2 &&
               ticks == 3,
           "script_register (the script waits and ends), tick_register (each frame) and keyboard_register");
    expect(has(r, "native_call=5") && has(r, "native_by_name_exists=1") && has(r, "native_exists_made_up=1") &&
               has(r, "native_exists_missing=0"),
           "natives by id and by name (0x5649 << 48 | joaat of the name), native_exists");
    expect(has(r, "game_image=1") && has(r, "game_find_bad_pattern=1") && has(r, "game_call=0") &&
               has(r, "game_call_result=42") && has(r, "game_call_script_heap=-4") && has(r, "game_call_too_many=-1"),
           "game_image, game_find, game_call (40 + 2); the script heap flag is unsupported; 13 arguments are too many");
    expect(has(r, "game_hook=0") && hooked == 22 && has(r, "game_unhook_unknown=-1"),
           "game_hook puts a detour on a function (11 then 22); unhooking a function not hooked is refused");
    expect(has(r, "ped_create_in_tick=-6") && has(r, "input_block=0") && has(r, "input_block_bad=-1") &&
               has(r, "notify=0") && has(r, "draw_image=0"),
           "ped_create (refused here: no game), input_block, notify and draw_image");
    expect(has(r, "global_ptr=1") && has(r, "world_get_all=-4") && has(r, "entity_ptr=1") && has(r, "static_ptr=1") &&
               has(r, "present_register=-4") && has(r, "present_unregister=-4") && has(r, "script_function_call=-4") &&
               has(r, "script_object_pin=-4") && has(r, "script_object_unpin=-4") && has(r, "hud_subtitle_show=-4") &&
               has(r, "hud_subtitle_clear=-4") && has(r, "hud_help_show=-4") && has(r, "hud_help_clear=-4") &&
               has(r, "script_context_enter=-4") && has(r, "script_context_leave=-4") &&
               has(r, "script_native_task=-4") && has(r, "script_task_is_completed=-4") && has(r, "script_owner_tick=-4"),
           "the functions ViceHook has no part for yet answer SHVI_E_UNSUPPORTED or null");
    expect(r.find("key=83/1\n") != std::string::npos, "a key reaches the plugin");
    reloadPlugins();
    char down[4] = "";
    GetEnvironmentVariableA("SHVI_STUB_UNLOAD", down, sizeof(down));
    expect(!strcmp(down, "1") && call(1) == 11, "a reload calls shvi_plugin_unload and the plugin's hook goes");
    for (auto& p : g_plugins) FreeLibrary(p.module);
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
