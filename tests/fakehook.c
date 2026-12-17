/* Stand-ins for other projects' ViceHook.dll, for tests/installtest.ps1. installer/install.ps1 reads their export
   tables, and the number getHookVersion returns, from the file; they are never loaded there. tests/loadertest.cpp
   loads fakehook_lean as the ViceHook.dll the loader finds (no DllMain: it only has to load). CMakeLists.txt builds five:
     fakehook_fork   ACDevkit's fork as Kerosene ships it: 0.3.4, with its 5 extra functions and getPadState
     fakehook_lean   the fork's 0.3.2 builds: getPadState, which official 0.3.2 lacks
     fakehook_newer  a ViceHook newer than this one: 127.0.0, which ViceHook won't reach
     fakehook_other  another mod with the same file name (mimilopa's VIceHook.dll exports only this)
     fakehook_vise   VISE's compatibility shim: 0.6.0, with vise_compat_* exports
   Built in Release, each getHookVersion is mov eax, imm32; ret, as in every ViceHook build. */
#define EXPORT __declspec(dllexport)

#ifdef FAKE_VERSION
EXPORT int getHookVersion(void) { return FAKE_VERSION; }
EXPORT void scriptRegister(void) {}
#endif
#ifdef FAKE_PADSTATE
EXPORT void getPadState(void) {}
#endif
#ifdef FAKE_KEROSENE
EXPORT void getHookKey(void) {}
EXPORT void setHookKey(void) {}
EXPORT void gameInView(void) {}
EXPORT void requestPluginReload(void) {}
EXPORT void setPerfLog(void) {}
#endif
#ifdef FAKE_OTHER
EXPORT void victory_on_title_mapped(void) {}
#endif
#ifdef FAKE_VISE
EXPORT void vise_compat_vicehook_init(void) {}
#endif
