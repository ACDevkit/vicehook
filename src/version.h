// ViceHook - its version. core.cpp's kHookVersion (what plugins get from getHookVersion, 0x00MMmmpp) and the version
// info Windows shows for ViceHook.dll and the loader (src/version.rc, loader/xinput1_4.rc) all come from here: bump it
// for every build you hand out.
#ifndef RC_INVOKED  // the resource compiler reads only the #defines
#pragma once
#endif

#define VICEHOOK_VERSION_MAJOR  0
#define VICEHOOK_VERSION_MINOR  3
#define VICEHOOK_VERSION_PATCH  5
#define VICEHOOK_VERSION_STRING "0.3.5"
