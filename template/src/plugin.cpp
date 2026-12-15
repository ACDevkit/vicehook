// A minimal ViceHook plugin: F12 opens a small menu with one item, "Heal me". Enter picks it, Backspace or F12 closes.
#include "natives.h"  // includes main.h, types.h and nativecaller.h

static bool g_open, g_picked;  // set by onKey, read by scriptMain: both run on the script thread

static void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (isUpNow || wasDownBefore) return;  // presses only, no key-up or repeat
    if (key == VK_F12) g_open = !g_open;
    else if (g_open && key == VK_RETURN) g_picked = true;
    else if (g_open && key == VK_BACK) g_open = false;
}

static void healMe() {
    Ped me = PLAYER::PLAYER_PED_ID();
    ENTITY::SET_ENTITY_HEALTH(me, ENTITY::GET_ENTITY_MAX_HEALTH(me, FALSE), Entity{}, FALSE, FALSE);
    showNotification("My plugin: healed");
}

static void scriptMain() {
    for (;;) {
        if (g_open) {
            blockGameKey(VK_RETURN);  // keep the menu's keys from the game while it is open
            blockGameKey(VK_BACK);
            drawRect(0.05f, 0.25f, 0.20f, 0.09f, 0x101418E0);
            drawText("My plugin", 0.06f, 0.255f, 0.024f, 0xFFFFFFFF, 0);
            drawRect(0.055f, 0.292f, 0.19f, 0.036f, 0xFFFFFF40);  // the selected item
            drawText("Heal me", 0.065f, 0.297f, 0.022f, 0xFFFFFFFF, 0);
        }
        if (g_picked) {  // natives only from the script fiber, never from onKey
            g_picked = false;
            healMe();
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
