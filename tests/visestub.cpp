// A VISE plugin for visetest: built against VISE's own header (sdk/compat/vise/vise.h), it calls every function of the
// host table once and writes down what came back. visetest reads that with vise_stub_report.
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>

#include "../sdk/compat/vise/vise.h"

namespace {
const vise_host_api_v1* H;
std::string R;  // "what=result" lines
int g_ticks, g_huds, g_pings, g_script;
uint64_t g_target, g_log;
vise_handle_t g_tick, g_hud, g_key, g_sub, g_hook;
int (*g_original)(int);

vise_str_view_t sv(const char* s) { return {s, strlen(s)}; }
void note(const char* what, long long v) {
    char b[160];
    snprintf(b, sizeof(b), "%s=%lld\n", what, v);
    R += b;
}
void noteStatus(const char* what, vise_status_t s) { R += std::string(what) + "=" + vise_status_name(s) + "\n"; }

int detour(int x) { return g_original(x) * 2; }

void VISE_CALL onLogLine(void*, uint64_t, vise_log_level_t, vise_str_view_t m) {
    if (std::string(m.data, m.len).find("stub says hello") != std::string::npos) R += "log_seen=1\n";
}

void VISE_CALL tick(void*, double) {
    g_ticks++;
    if (g_ticks == 1) {
        vise_native_ctx_v1 c{};
        c.size = sizeof(c);
        c.arg_count = 2, c.args[0] = 2, c.args[1] = 3;
        vise_status_t st = H->invoke_native(H->ctx, 0x1234, &c);
        noteStatus("invoke_native", st);
        note("invoke_native_result", st == VISE_OK ? static_cast<long long>(c.returns[0]) : -1);
        note("invoke_native_count", c.return_count);
        noteStatus("invoke_native_missing", H->invoke_native(H->ctx, 0x9999, &c));
        vise_target_image_info_v1 t{};
        t.size = sizeof(t);
        noteStatus("target_image", H->target_image(H->ctx, &t));
        note("target_image_has_base", t.base_address != 0 && t.image_size != 0);
        if (g_target) {
            vise_hook_desc_v1 d{};
            d.size = sizeof(d), d.target_rva = g_target, d.detour = reinterpret_cast<void*>(&detour);
            d.original = reinterpret_cast<void**>(&g_original);
            noteStatus("register_hook", H->register_hook(H->ctx, &d, &g_hook));
            vise_hook_desc_v1 bad = d;
            const uint8_t wrong[4] = {0xDE, 0xAD, 0xBE, 0xEF};
            bad.expected = wrong, bad.expected_len = 4;
            vise_handle_t h2{};
            noteStatus("register_hook_wrong_bytes", H->register_hook(H->ctx, &bad, &h2));
        }
        uint64_t last = 0;
        noteStatus("read_log", H->read_log(H->ctx, 0, onLogLine, nullptr, &last));
        note("read_log_last_moved", last > 0);
        g_log = last;
    }
    if (g_ticks == 3) {
        noteStatus("unregister_tick", H->unregister_tick(H->ctx, g_tick));
        noteStatus("unregister_hud", H->unregister_hud(H->ctx, g_hud));
        noteStatus("unregister_key", H->unregister_key(H->ctx, g_key));
        noteStatus("unsubscribe_event", H->unsubscribe_event(H->ctx, g_sub));
        noteStatus("unregister_tick_again", H->unregister_tick(H->ctx, g_tick));
        if (g_hook.id) noteStatus("unregister_hook", H->unregister_hook(H->ctx, g_hook));
    }
}

void VISE_CALL hud(void*, const vise_draw_api_v1* d) {
    if (g_huds++) return;
    note("hud_viewport", static_cast<long long>(d->viewport_width * 10000 + d->viewport_height));
    d->draw_rect(d->ctx, 10, 10, 100, 20, 1, 0, 0, 1, 4);
    d->draw_rect_outline(d->ctx, 10, 10, 100, 20, 0, 1, 0, 1, 4, 2);
    d->draw_line(d->ctx, 0, 0, 50, 50, 0, 0, 1, 1, 1);
    d->draw_text(d->ctx, 20, 20, sv("VISE stub"), 1.0f, 1, 1, 1, 1, VISE_TEXT_ALIGN_LEFT);
    d->draw_text_px(d->ctx, 20, 40, sv("VISE stub"), 18.0f, VISE_TEXT_WEIGHT_BOLD, 1, 1, 1, 1, VISE_TEXT_ALIGN_CENTER);
    float w = -1, h = -1;
    d->measure_text_px(d->ctx, sv("VISE stub"), 18.0f, VISE_TEXT_WEIGHT_REGULAR, &w, &h);
    note("measure_text_px_height", static_cast<long long>(h));
    d->measure_text(d->ctx, sv("x"), 0.0f, &w, &h);
    note("measure_text_zero", static_cast<long long>(w * 100 + h));
}

void VISE_CALL key(void*, uint32_t vk, int32_t down, uint32_t) {
    char b[64];
    snprintf(b, sizeof(b), "key=%u/%d\n", vk, down);
    R += b;
}

void VISE_CALL onPing(void*, vise_str_view_t name, vise_str_view_t json) {
    g_pings++;
    R += "event=" + std::string(name.data, name.len) + " " + std::string(json.data ? json.data : "", json.len) + "\n";
}

void VISE_CALL script(void*) {
    g_script = 1;
    noteStatus("script_wait", H->script_wait(H->ctx, 0));
    g_script = 2;
    vise_native_ctx_v1 c{};
    c.size = sizeof(c);
    c.arg_count = 2, c.args[0] = 40, c.args[1] = 2;
    vise_status_t st = H->invoke_native(H->ctx, 0x1234, &c);
    note("script_native", st == VISE_OK ? static_cast<long long>(c.returns[0]) : -1);
    noteStatus("script_wait_too_long", H->script_wait(H->ctx, 70000));
    g_script = 3;
}
}  // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!vise_host_compatible(host)) return VISE_ERR_ABI_MISMATCH;
    H = host;
    info->name = sv("VISE stub"), info->version = sv("1.0"), info->author = sv("ViceHook tests");
    host->log(host->ctx, VISE_LOG_INFO, sv("stub says hello"));
    for (const char* c : {"script_tick", "events", "keyboard", "fibers", "overlay", "overlay_draw", "natives",
                          "target_image", "pause_menu", "hooks", "log_read", "no_such_capability"}) {
        int32_t on = -1;
        vise_status_t st = host->query_capability(host->ctx, sv(c), &on);
        note((std::string("cap_") + c).c_str(), st == VISE_OK ? on : -1);
    }
    noteStatus("register_tick", host->register_tick(host->ctx, tick, nullptr, &g_tick));
    noteStatus("register_hud", host->register_hud(host->ctx, hud, nullptr, &g_hud));
    noteStatus("register_key", host->register_key(host->ctx, key, nullptr, &g_key));
    noteStatus("subscribe_event", host->subscribe_event(host->ctx, sv("stub.ping"), onPing, nullptr, &g_sub));
    vise_handle_t s{};
    noteStatus("register_script", host->register_script(host->ctx, script, nullptr, &s));
    vise_handle_t u{};
    noteStatus("register_ui", host->register_ui(host->ctx, sv("tab"), nullptr, nullptr, &u));
    noteStatus("unregister_ui", host->unregister_ui(host->ctx, u));
    vise_pause_entry_desc_v1 pe{};
    pe.size = sizeof(pe), pe.label = sv("Stub");
    noteStatus("register_pause_entry", host->register_pause_entry(host->ctx, &pe, &u));
    noteStatus("unregister_pause_entry", host->unregister_pause_entry(host->ctx, u));
    noteStatus("set_pause_page_active", host->set_pause_page_active(host->ctx, u, 1));
    noteStatus("return_to_pause_entry", host->return_to_pause_entry(host->ctx, u));
    vise_native_ctx_v1 c{};
    c.size = sizeof(c);
    noteStatus("invoke_interface", host->invoke_interface(host->ctx, 1, 0, &c));
    noteStatus("invoke_native_at_init", host->invoke_native(host->ctx, 0x1234, &c));
    uint64_t hash = 0;
    noteStatus("resolve_native_name", host->resolve_native_name(host->ctx, sv("PLAYER::PLAYER_PED_ID"), &hash));
    note("resolve_native_name_is_player_ped_id", hash == 0x6471F11FF69D8A77ull);
    noteStatus("resolve_native_name_missing", host->resolve_native_name(host->ctx, sv("NO_SUCH_NATIVE"), &hash));
    int32_t open = -1;
    noteStatus("is_menu_open", host->is_menu_open(host->ctx, &open));
    note("is_menu_open_value", open);
    noteStatus("emit_event", host->emit_event(host->ctx, sv("stub.ping"), sv("{\"n\":1}"), 0));
    noteStatus("emit_event_exclude_self", host->emit_event(host->ctx, sv("stub.ping"), sv("{\"n\":2}"), VISE_EVENT_EMIT_EXCLUDE_SELF));
    noteStatus("emit_event_star", host->emit_event(host->ctx, sv("*"), sv(""), 0));
    noteStatus("script_wait_at_init", host->script_wait(host->ctx, 0));
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1*) { SetEnvironmentVariableA("VISE_STUB_SHUTDOWN", "1"); }

extern "C" __declspec(dllexport) const char* vise_stub_report(int* ticks, int* huds, int* pings, int* script) {
    *ticks = g_ticks, *huds = g_huds, *pings = g_pings, *script = g_script;
    return R.c_str();
}
extern "C" __declspec(dllexport) void vise_stub_target(uint64_t rva) { g_target = rva; }
