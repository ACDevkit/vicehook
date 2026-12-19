// Hop as a ScriptHook VI plugin: Page Up lifts the player 3 m. The "before" of docs/porting/from-scripthook-vi.md;
// after/hop.cpp is the same plugin on ViceHook's own API. It builds against VISE's MIT header for ScriptHook VI's
// table (sdk/compat/shvi/shvi.h).
#include "shvi.h"

#define KEY_PAGE_UP 0x21

static const shvi_api* api;
static volatile int wanted;  // the key arrives outside the script, so it leaves a note for it

static void onKey(uint32_t vk, int isDown, void* user) {
    (void)user;
    if (vk == KEY_PAGE_UP && isDown) wanted = 1;
}

// One native: its name hashed into ScriptHook VI's id, then each argument cell.
static uint64_t* call(const char* name, const uint64_t* cells, int n) {
    api->native_init(shvi_engine_hash(name));
    for (int i = 0; i < n; i++) api->native_push64(cells[i]);
    return api->native_call();
}

static void hop(void) {
    uint64_t* r = call("PLAYER_PED_ID", NULL, 0);
    uint64_t me[2] = {r[0], r[1]};  // a handle is two cells

    uint64_t get[3] = {me[0], me[1], 1};
    r = call("GET_ENTITY_COORDS", get, 3);
    float at[4];  // x and y in the first cell, z in the second
    memcpy(at, r, sizeof at);
    at[2] += 3.0f;

    uint64_t set[9] = {me[0], me[1]};  // cells 4 to 7 are the four FALSE flags
    memcpy(&set[2], at, sizeof at);
    set[8] = shvi_f2u(-1.0f);
    call("SET_ENTITY_COORDS", set, 9);
    if (SHVI_API_HAS(api, notify)) api->notify("Hop: up 3 m", 3000);
}

static void scriptMain(void* user) {
    (void)user;
    for (;;) {
        if (wanted) wanted = 0, hop();
        api->script_wait(0);
    }
}

SHVI_PLUGIN_EXPORT int shvi_plugin_load(const shvi_api* a) {
    if (!a || a->abi_major != SHVI_ABI_MAJOR || !SHVI_API_HAS(a, keyboard_register)) return SHVI_E_ABI_MISMATCH;
    api = a;
    if (api->keyboard_register(onKey, NULL) != SHVI_OK) return SHVI_E_FAILED;
    return api->script_register(SHVI_THIS_MODULE, scriptMain, NULL);
}

SHVI_PLUGIN_EXPORT void shvi_plugin_unload(void) { api->module_unregister(SHVI_THIS_MODULE); }
