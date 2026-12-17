/* The SDK header as plain C: main.h and types.h compile as C11 and link against ViceHook.lib, with the layouts that
   Rust, Zig and C# bindings read from them. Built in CI, never run. */
#include <stddef.h>

#include "../sdk/inc/main.h"

_Static_assert(sizeof(Entity) == 16 && sizeof(Vector3) == 16, "two cells");
_Static_assert(offsetof(Vector3, z) == 8, "z in the second cell");
_Static_assert(sizeof(VhPad) == 12 && offsetof(VhPad, thumbLX) == 4, "XINPUT_GAMEPAD's layout");
_Static_assert(sizeof(VhFlow) == 16 && offsetof(VhFlow, activeNodes) == 12, "VhFlow");
_Static_assert(sizeof(bool) == 1, "gameStoryKnown returns one byte, as C++ bool");

static void ScriptMain(void) {
    for (;;) {
        Ped none = {0, 0};
        Vector3 at = {1.0f, 2.0f, 3.0f, 0.0f};
        VhPad pad;
        if (getPadState(&pad) && gameStoryKnown()) drawText("C", 0.5f, 0.5f, 0.02f, 0xFFFFFFFFu, 0);
        spawnPed(0, at, 0.0f, &none);
        scriptWait(0);
    }
}

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) scriptRegister(module, ScriptMain);
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
