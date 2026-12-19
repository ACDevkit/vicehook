// Hop on ViceHook: Page Up lifts the player 3 m. The "after" of docs/porting/from-vise.md and
// from-scripthook-vi.md: before/vise-hop.c and before/shvi-hop.c ported to ViceHook's own API.
#include "natives.h"  // includes main.h, types.h and nativecaller.h

static bool g_wanted = false;  // natives run only in the script, so the key leaves a note for it

static void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (key == VK_PRIOR && !wasDownBefore && !isUpNow) g_wanted = true;
}

static void scriptMain() {
    for (;;) {
        if (g_wanted) {
            g_wanted = false;
            Ped me = PLAYER::PLAYER_PED_ID();
            Vector3 at = ENTITY::GET_ENTITY_COORDS(me, TRUE);
            at.z += 3.0f;
            ENTITY::SET_ENTITY_COORDS(me, at, FALSE, FALSE, FALSE, FALSE, -1.0f);
            showNotification("Hop: up 3 m");
        }
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
    }
    return TRUE;
}
