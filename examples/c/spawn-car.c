/* A ViceHook plugin in plain C (C11, main.h only): F7 puts a Banshee 5 m in front of you.
 * natives.h is C++, so the natives are called by id here, as main.h's nativeInit, nativePush64 and nativeCall do. */
#include <stdio.h>
#include <string.h>
#include "main.h"

#define F7 0x76
static volatile int pressed;

static void onKey(DWORD key, WORD repeats, BYTE scan, BOOL ext, BOOL alt, BOOL wasDown, BOOL isUp) {
    (void)repeats, (void)scan, (void)ext, (void)alt;
    if (key == F7 && !isUp && !wasDown) pressed = 1;
}

static void pushEntity(Entity e) { nativePush64(e.a); nativePush64(e.b); }

static void scriptMain(void) {
    logLine("spawn-car (C): started, F7 for a Banshee");
    for (;;) {
        if (pressed) {
            pressed = 0;
            nativeInit(0x6471F11FF69D8A77ull); /* PLAYER::PLAYER_PED_ID */
            uint64_t* r = nativeCall();
            Entity me = {r[0], r[1]};
            nativeInit(0x4F1ED7B7E7660CD7ull); /* ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS */
            pushEntity(me);
            Vector3 ahead = {0.0f, 5.0f, 0.0f, 0.0f};
            uint64_t two[2];
            memcpy(two, &ahead, 16);
            nativePush64(two[0]);
            nativePush64(two[1]);
            r = nativeCall();
            Vector3 at;
            memcpy(&at, r, 16);
            nativeInit(0x91D0AAF83DCF226Aull); /* ENTITY::GET_ENTITY_HEADING */
            pushEntity(me);
            float heading;
            memcpy(&heading, nativeCall(), 4);
            Vehicle car;
            /* banshee's model key (menu/spawnlist.h) */
            if (spawnVehicle(0x4892BE1F9E76DE37ull, at, heading, &car)) {
                char line[96];
                snprintf(line, sizeof line, "spawn-car (C): a banshee at %.1f %.1f %.1f", at.x, at.y, at.z);
                logLine(line);
                showNotification("Here's a Banshee");
            } else {
                showNotification("No car: see ViceHook.log");
            }
        }
        scriptWait(0);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
    }
    return TRUE;
}
