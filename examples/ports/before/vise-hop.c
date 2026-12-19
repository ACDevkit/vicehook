// Hop as a VISE plugin: Page Up lifts the player 3 m. The "before" of docs/porting/from-vise.md; after/hop.cpp is
// the same plugin on ViceHook's own API. It builds against VISE's MIT header (sdk/compat/vise/vise.h).
#include <string.h>

#include "vise.h"

#define PLAYER_PED_ID 0x6471F11FF69D8A77ull
#define GET_ENTITY_COORDS 0x6C660BB25792A0F9ull
#define SET_ENTITY_COORDS 0xF9F5FD94F97BC258ull
#define KEY_PAGE_UP 0x21

static const vise_host_api_v1* host;
static vise_handle_t tick, key;
static volatile int wanted;  // a key callback may not call natives, so it leaves a note for the tick

static vise_str_view_t sv(const char* s) {
    vise_str_view_t v = {s, strlen(s)};
    return v;
}

static int call(uint64_t hash, vise_native_ctx_v1* c) { return host->invoke_native(host->ctx, hash, c) == VISE_OK; }

static void VISE_CALL onKey(void* user, uint32_t vk, int32_t down, uint32_t modifiers) {
    (void)user, (void)modifiers;
    if (vk == KEY_PAGE_UP && down) wanted = 1;
}

static void VISE_CALL onTick(void* user, double dt) {
    (void)user, (void)dt;
    if (!wanted) return;
    wanted = 0;
    vise_native_ctx_v1 c;
    memset(&c, 0, sizeof c);
    c.size = sizeof c;
    if (!call(PLAYER_PED_ID, &c)) return;
    uint64_t me[2] = {c.returns[0], c.returns[1]};  // a handle is two cells

    c.arg_count = 3, c.args[0] = me[0], c.args[1] = me[1], c.args[2] = 1;
    if (!call(GET_ENTITY_COORDS, &c)) return;
    float at[4];  // x and y in the first cell, z in the second
    memcpy(at, c.returns, sizeof at);
    at[2] += 3.0f;

    memset(c.args, 0, sizeof c.args);
    c.arg_count = 9, c.args[0] = me[0], c.args[1] = me[1];
    memcpy(&c.args[2], at, sizeof at);  // cells 4 to 7 are the four FALSE flags
    float range = -1.0f;
    memcpy(&c.args[8], &range, sizeof range);
    if (call(SET_ENTITY_COORDS, &c)) host->log(host->ctx, VISE_LOG_INFO, sv("Hop: up 3 m"));
}

VISE_PLUGIN_ENTRY(const vise_host_api_v1* h, vise_plugin_info_v1* info) {
    if (!vise_host_compatible(h)) return VISE_ERR_ABI_MISMATCH;
    host = h;
    info->size = sizeof *info, info->abi_major = VISE_ABI_MAJOR, info->abi_minor = VISE_ABI_MINOR;
    info->name = sv("Hop"), info->version = sv("1.0.0"), info->author = sv("ViceHook example");
    if (h->register_tick(h->ctx, onTick, NULL, &tick) != VISE_OK) return VISE_ERR_INTERNAL;
    return h->register_key(h->ctx, onKey, NULL, &key);
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* h) {
    h->unregister_key(h->ctx, key);
    h->unregister_tick(h->ctx, tick);
}
