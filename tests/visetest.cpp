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
// The ViceHook pages titled TITLE: how many, and the last one's id
int pagesTitled(const char* title, int* last) {
    int ids[64];
    const int n = std::min(menuPageList(ids, 64), 64);
    int count = 0;
    char t[160];
    for (int i = 0; i < n; i++)
        if (menuPageInfo(ids[i], t, sizeof(t)) >= 0 && !strcmp(t, title)) count++, *last = ids[i];
    return count;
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
    {  // the stub's own second DLL, beside it (the plugin loads it itself)
        std::wstring core = argv[1];
        core = core.substr(0, core.find_last_of(L"\\/") + 1) + L"visestubcore.dll";
        expect(CopyFileW(core.c_str(), (g_dir + L"\\visestubcore.dll").c_str(), FALSE) != 0, "the stub's own DLL placed beside it");
    }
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
    auto shviCalls = reinterpret_cast<int (*)()>(GetProcAddress(m, "vise_stub_shvi_calls"));
    expect(shviCalls && shviCalls() == 0, "a plugin with both entries (VISE and ScriptHook VI) is started once, on the VISE host");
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
    expect(has(r, "menu_ext=1") && has(r, "menu_ext_version=11") && has(r, "menu_submenu=ok") && has(r, "menu_action=ok") &&
               has(r, "menu_toggle=ok") && has(r, "menu_set_toggle=ok") && has(r, "menu_action_no_label=invalid_arg") &&
               has(r, "menu_unregister=not_supported"),
           "vise_menu_ext_v1: found through GetModuleHandle(\"vise-menu.asi\"); submenu, action and toggle register, "
           "an empty label is invalid_arg, unregister is not_supported");
    expect(has(r, "core_loaded=1") && has(r, "core_menu_ext=1") && has(r, "core_walk_menu_ext=1"),
           "vise_menu_ext_v1: a DLL the plugin loads itself (as Modmee's core) finds it through GetModuleHandle, and by "
           "walking the modules' file names");
    {
        auto stubMenu = reinterpret_cast<int (*)(int*)>(GetProcAddress(m, "vise_stub_menu"));
        int page = 0, toggle = -1;
        VhMenuItem info{sizeof(VhMenuItem)};
        const bool one = pagesTitled("Stub page", &page) == 1 && menuPageInfo(page, nullptr, 0) == 2;
        const bool off = menuItemInfo(page, 1, &info, nullptr, 0, nullptr, 0) == VH_ITEM_TOGGLE && info.value == 0;
        const bool used = menuItemUse(page, 0, 0) && menuItemUse(page, 1, 1) && stubMenu && stubMenu(&toggle) == 1 && toggle == 1;
        expect(one && off && used,
               "the plugin's submenu is one ViceHook menu page with its two items; set_toggle_state shows; using the "
               "items calls the plugin's action and toggle");
    }
    reloadPlugins();
    char shviDown[4] = "";
    GetEnvironmentVariableA("VISE_STUB_SHVI_UNLOAD", shviDown, sizeof(shviDown));
    expect(!shviDown[0], "a reload doesn't call shvi_plugin_unload on a plugin the VISE host started");
    char down[4] = "";
    GetEnvironmentVariableA("VISE_STUB_SHUTDOWN", down, sizeof(down));
    expect(!strcmp(down, "1") && g_plugins.size() == 1 && viseHostOf(g_plugins[0].module),
           "a reload calls vise_plugin_shutdown, and the plugin loads again with a new host table");
    {
        int page = 0;
        expect(pagesTitled("Stub page", &page) == 1 && menuPageInfo(page, nullptr, 0) == 2,
               "after a reload the plugin's submenu is there once more, with its two items");
    }
    for (auto& p : g_plugins) FreeLibrary(p.module);
    printf(g_failed ? "FAIL (%d)\n" : "PASS\n", g_failed);
    return g_failed ? 1 : 0;
}
