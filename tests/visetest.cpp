// Offline check of the VISE plugin host (src/visehost.cpp), no game: loads visestub.asi, a VISE plugin built against
// VISE's own header that calls every function of the host table, runs a few ticks and reads what it got back. This exe
// stands in for the game image (for target_image and register_hook), and a made-up native 0x1234 adds its two
// arguments.
//   visetest.exe <visestub.asi>
#include "../src/core.cpp"

namespace {
int g_failed;
void expect(bool ok, const char* what) {
    printf("%s %s\n", ok ? "pass" : "FAIL", what);
    if (!ok) g_failed++;
}
void fakeAdd(NativeContext* c) { c->ret[0] = c->args[0] + c->args[1]; }
__declspec(noinline) int addTen(int x) {
    volatile int ten = 10;
    return x + ten;
}
bool has(const std::string& report, const char* line) { return report.find(std::string(line) + "\n") != std::string::npos; }
}  // namespace

int wmain(int argc, wchar_t** argv) {
    if (argc < 2) return fprintf(stderr, "usage: visetest <visestub.asi>\n"), 2;
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    g_dir = std::wstring(tmp) + L"vh-visetest-mods";
    CreateDirectoryW(g_dir.c_str(), nullptr);
    expect(CopyFileW(argv[1], (g_dir + L"\\visestub.asi").c_str(), FALSE) != 0, "the stub plugin placed in the mods folder");
    expect(MH_Initialize() == MH_OK, "MinHook");
    indexTable();
    g_tickThread = GetCurrentThreadId();
    g_base = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    g_natives[0x1234] = reinterpret_cast<void*>(&fakeAdd);
    overlaySizeForTest(1280, 720);
    SetEnvironmentVariableA("VISE_STUB_SHUTDOWN", nullptr);

    expect(loadPlugins() == 1 && viseHostOf(g_plugins[0].module), "the stub loads, with a VISE host table of its own");
    const HMODULE m = g_plugins.empty() ? nullptr : g_plugins[0].module;
    if (!m) return 1;
    auto report = reinterpret_cast<const char* (*)(int*, int*, int*, int*)>(GetProcAddress(m, "vise_stub_report"));
    auto target = reinterpret_cast<void (*)(uint64_t)>(GetProcAddress(m, "vise_stub_target"));
    int (*volatile call)(int) = addTen;
    target(reinterpret_cast<uint8_t*>(&addTen) - g_base);
    runScripts();  // tick 1: native, image, hook, log; the HUD draws; the script waits once
    const int hooked = call(1);
    eventsTick(false);  // the pings emitted at init
    for (KeyboardHandler k : g_keyboard) k('V', 1, 0, FALSE, FALSE, FALSE, FALSE);
    for (int i = 0; i < 4; i++) runScripts(), eventsTick(false);  // tick 3 unregisters everything
    for (KeyboardHandler k : g_keyboard) k('W', 1, 0, FALSE, FALSE, FALSE, TRUE);  // no handler of the stub any more
    eventEmit("stub.ping", "{\"n\":3}"), eventsTick(false);  // unsubscribed: not delivered
    int ticks = 0, huds = 0, pings = 0, script = 0;
    const std::string r = report(&ticks, &huds, &pings, &script);
    printf("%s", r.c_str());

    expect(has(r, "cap_script_tick=1") && has(r, "cap_events=1") && has(r, "cap_keyboard=1") && has(r, "cap_fibers=1") &&
               has(r, "cap_overlay_draw=1") && has(r, "cap_natives=1") && has(r, "cap_target_image=1") &&
               has(r, "cap_hooks=1") && has(r, "cap_log_read=1"),
           "capabilities: the nine this host has");
    expect(has(r, "cap_overlay=0") && has(r, "cap_pause_menu=0") && has(r, "cap_no_such_capability=0"),
           "capabilities: VISE's ImGui tabs and the pause menu are absent, an unknown name is 0 and OK");
    expect(has(r, "register_ui=not_supported") && has(r, "register_pause_entry=not_supported") &&
               has(r, "unregister_pause_entry=not_found") && has(r, "set_pause_page_active=not_found") &&
               has(r, "return_to_pause_entry=not_found") && has(r, "invoke_interface=not_supported") &&
               has(r, "unregister_ui=not_found"),
           "the absent functions answer not_supported (and not_found for a handle)");
    expect(has(r, "register_tick=ok") && has(r, "register_hud=ok") && has(r, "register_key=ok") &&
               has(r, "subscribe_event=ok") && has(r, "register_script=ok"),
           "register_tick, register_hud, register_key, subscribe_event and register_script");
    expect(has(r, "resolve_native_name=ok") && has(r, "resolve_native_name_is_player_ped_id=1") &&
               has(r, "resolve_native_name_missing=not_found"),
           "resolve_native_name: \"PLAYER::PLAYER_PED_ID\" by its id; an unknown name is not_found");
    expect(has(r, "invoke_native_at_init=unavailable") && has(r, "invoke_native=ok") && has(r, "invoke_native_result=5") &&
               has(r, "invoke_native_count=1") && has(r, "invoke_native_missing=not_found") && has(r, "script_native=42"),
           "invoke_native: unavailable outside the script thread; in a tick and in a script it runs (2 + 3, 40 + 2)");
    expect(has(r, "is_menu_open=ok") && has(r, "is_menu_open_value=0") && has(r, "target_image=ok") &&
               has(r, "target_image_has_base=1"),
           "is_menu_open and target_image");
    expect(ticks == 3 && has(r, "unregister_tick=ok") && has(r, "unregister_tick_again=not_found"),
           "ticks run each frame until unregister_tick (3 of 5)");
    expect(huds == 3 && has(r, "hud_viewport=12800720") && has(r, "measure_text_px_height=18") &&
               has(r, "measure_text_zero=0") && has(r, "unregister_hud=ok"),
           "the HUD draws each frame until unregister_hud (its list is taken before that frame's ticks), in pixels of the "
           "window; measure_text, and 0 for a size of 0");
    expect(r.find("key=86/1\n") != std::string::npos && r.find("key=87") == std::string::npos && has(r, "unregister_key=ok"),
           "register_key: a key reaches the plugin until unregister_key");
    expect(pings == 1 && has(r, "event=stub.ping {\"n\":1}") && has(r, "emit_event=ok") &&
               has(r, "emit_event_exclude_self=ok") && has(r, "emit_event_star=invalid_arg") && has(r, "unsubscribe_event=ok"),
           "events: delivered at the next tick; EXCLUDE_SELF skips the plugin's own subscription; \"*\" is not a name");
    expect(script == 3 && has(r, "script_wait=ok") && has(r, "script_wait_too_long=invalid_arg") &&
               has(r, "script_wait_at_init=unavailable"),
           "register_script: the fiber waits and ends; script_wait is unavailable outside a fiber, 70 s is too long");
    expect(has(r, "register_hook=ok") && hooked == 22 && has(r, "register_hook_wrong_bytes=not_found") &&
               has(r, "unregister_hook=ok") && call(1) == 11,
           "register_hook: a detour on a function of the image (11 then 22); wrong expected bytes are not_found; removed");
    expect(has(r, "read_log=ok") && has(r, "read_log_last_moved=1") && has(r, "log_seen=1"),
           "read_log: the host's log lines, with the plugin's own");
    reloadPlugins();
    char down[4] = "";
    GetEnvironmentVariableA("VISE_STUB_SHUTDOWN", down, sizeof(down));
    expect(!strcmp(down, "1") && g_plugins.size() == 1 && viseHostOf(g_plugins[0].module),
           "a reload calls vise_plugin_shutdown, and the plugin loads again with a new host table");
    for (auto& p : g_plugins) FreeLibrary(p.module);
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
