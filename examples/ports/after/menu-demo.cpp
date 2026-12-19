// Menu demo on ViceHook: the shape of a Menyoo DX12 plugin (a submenu with an action, a toggle, a slider and a child
// submenu, and a badge drawn every frame) on ViceHook's menu pages. The "after" of docs/porting/from-menyoo.md.
// ViceMenu shows the pages under Plugins; any other menu that reads ViceHook's page registry can too.
#include "natives.h"  // includes main.h, types.h and nativecaller.h

static bool g_badge = false;
static int g_speed = 100;  // per cent: menu sliders take whole numbers

static VhMenuItem item(int kind, const char* label, VhMenuCallback fn) {
    VhMenuItem i = {};
    i.size = sizeof i, i.kind = kind, i.label = label, i.callback = fn;
    return i;
}

// Menu callbacks run in the plugin's script, so they may call natives (but not WAIT).
static void onHop(int, int, int, void*) {
    Ped me = PLAYER::PLAYER_PED_ID();
    Vector3 at = ENTITY::GET_ENTITY_COORDS(me, TRUE);
    at.z += 3.0f;
    ENTITY::SET_ENTITY_COORDS(me, at, FALSE, FALSE, FALSE, FALSE, -1.0f);
    showNotification("Menu demo: up 3 m");
}
static void onBadge(int, int, int on, void*) { g_badge = on != 0; }
static void onSpeed(int, int, int value, void*) {
    g_speed = value;
    if (value == 100) MISC::SET_TIME_SCALE(1.0f);
}
static void onNoon(int, int, int, void*) { CLOCK::SET_CLOCK_TIME(12, 0, 0, FALSE); }

static void addPages(HMODULE module) {
    int toys = menuPageAdd(module, "Menu demo: toys");  // a page is made before the link to it
    VhMenuItem noon = item(VH_ITEM_ACTION, "Noon", onNoon);
    menuItemAdd(toys, &noon);  // the menu copies an item, so it can live on the stack

    int page = menuPageAdd(module, "Menu demo");
    VhMenuItem hop = item(VH_ITEM_ACTION, "Hop up 3 m", onHop);
    VhMenuItem badge = item(VH_ITEM_TOGGLE, "Badge", onBadge);
    VhMenuItem speed = item(VH_ITEM_SLIDER, "Game speed %", onSpeed);
    speed.value = 100, speed.min = 25, speed.max = 100, speed.step = 25;
    VhMenuItem link = item(VH_ITEM_LINK, "Toys", nullptr);
    link.link = toys;
    const VhMenuItem* items[] = {&hop, &badge, &speed, &link};
    for (const VhMenuItem* i : items) menuItemAdd(page, i);
}

static HMODULE g_module;

static void scriptMain() {
    addPages(g_module);  // pages go with a reload, so they are made here and not in DllMain
    for (;;) {
        if (g_speed != 100) MISC::SET_TIME_SCALE(g_speed / 100.0f);  // the game resets its speed each frame
        if (g_badge) {
            drawRect(0.02f, 0.03f, 0.2f, 0.04f, 0x0E121EE0);
            drawText("Menu demo", 0.03f, 0.035f, 0.025f, 0x00F5FFFF, 0);
        }
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) g_module = module, scriptRegister(module, scriptMain);
    else if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
