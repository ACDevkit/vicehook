// A plugin built against an old release's SDK: tests/oldsdk/<version> holds that tag's main.h and types.h. It imports
// every export the release had, so it loads only where all of them are there. oldpluginhost.exe loads it beside the
// ViceHook.dll built here and calls oldCheck, which calls through the old declarations.
#include "main.h"

static void ScriptMain() {
    for (;;) scriptWait(0);
}

// Each export's address, so the import table names them all.
extern "C" __declspec(dllexport) const void* const oldImports[] = {
    &scriptRegister, &scriptUnregister, &scriptWait, &nativeInit, &nativePush64, &nativeCall, &nativeExists,
    &keyboardHandlerRegister, &keyboardHandlerUnregister, &drawRect, &drawText, &getGameVersion, &getHookVersion,
    &logLine, &getGameBase,
#ifdef OLD_SDK_0_6_0
    &blockGameInput, &getPadState, &createTexture, &drawImage, &showNotification, &spawnObject, &spawnVehicle,
    &spawnPed, &giveWeapon, &addStoryCash, &flowRun,
#endif
};

extern "C" __declspec(dllexport) uint32_t oldCheck() {
    logLine("oldplugin: built against an old SDK, calling this ViceHook");
    return getHookVersion();
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) scriptRegister(module, ScriptMain);
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
