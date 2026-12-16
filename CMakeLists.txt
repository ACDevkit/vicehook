cmake_minimum_required(VERSION 3.21)
project(ViceHook CXX C)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "ViceHook is x64 only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # no VC++ redist needed

include(FetchContent)
FetchContent_Declare(minhook
  GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
  GIT_TAG v1.3.3)
FetchContent_GetProperties(minhook)
if(NOT minhook_POPULATED)
  FetchContent_Populate(minhook)  # v1.3.3 has no CMake build of its own
endif()
add_library(minhook STATIC
  ${minhook_SOURCE_DIR}/src/buffer.c ${minhook_SOURCE_DIR}/src/hook.c ${minhook_SOURCE_DIR}/src/trampoline.c
  ${minhook_SOURCE_DIR}/src/hde/hde64.c)
target_include_directories(minhook PUBLIC ${minhook_SOURCE_DIR}/include)

# Lua 5.4 for ViceMenu's Lua mods (docs/lua-api.md). Source only, built here; nothing extra to ship.
FetchContent_Declare(lua
  URL https://www.lua.org/ftp/lua-5.4.7.tar.gz
  URL_HASH SHA256=9fbf5e28ef86c69858f6d3d34eccc32e911c1a28b4120ff3e84aaa70cfbf1e30)
FetchContent_GetProperties(lua)
if(NOT lua_POPULATED)
  FetchContent_Populate(lua)
endif()
set(LUA_SOURCES lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable
  ltm lundump lvm lzio lauxlib lbaselib lcorolib ldblib liolib lmathlib loadlib loslib lstrlib ltablib lutf8lib linit)
list(TRANSFORM LUA_SOURCES PREPEND ${lua_SOURCE_DIR}/src/)
list(TRANSFORM LUA_SOURCES APPEND .c)
# Compiled as C++, so a Lua error unwinds through ViceMenu's C++ frames with their destructors.
set_source_files_properties(${LUA_SOURCES} ${lua_SOURCE_DIR}/src/lua.c PROPERTIES LANGUAGE CXX)
add_library(lua54 STATIC ${LUA_SOURCES})
target_include_directories(lua54 PUBLIC ${lua_SOURCE_DIR}/src)
# The stock interpreter, source unchanged, to run a mod's offline tests (template-lua/README.md): build/Release/lua.exe
add_executable(lua ${LUA_SOURCES} ${lua_SOURCE_DIR}/src/lua.c)

# The version info Windows shows for ViceHook.dll and ViceMenu.asi (src/versioninfo.rch): the version is read from
# kHookVersion in src/core.cpp, the one place it is set, into build/generated/vh_version.h.
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/src/core.cpp VH_VERSION_LINE
  REGEX "^constexpr uint32_t kHookVersion = 0x[0-9A-Fa-f]+")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS src/core.cpp)  # a version bump reconfigures by itself
if(NOT VH_VERSION_LINE MATCHES "= 0x([0-9A-Fa-f][0-9A-Fa-f])([0-9A-Fa-f][0-9A-Fa-f])([0-9A-Fa-f][0-9A-Fa-f])([^0-9A-Fa-f]|$)")
  message(FATAL_ERROR "src/core.cpp: no 'constexpr uint32_t kHookVersion = 0xMMmmpp;' line to take the version from")
endif()
math(EXPR VH_VERSION_MAJOR "0x${CMAKE_MATCH_1}" OUTPUT_FORMAT DECIMAL)
math(EXPR VH_VERSION_MINOR "0x${CMAKE_MATCH_2}" OUTPUT_FORMAT DECIMAL)
math(EXPR VH_VERSION_PATCH "0x${CMAKE_MATCH_3}" OUTPUT_FORMAT DECIMAL)
configure_file(src/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/vh_version.h @ONLY)

# The loader: ViceHook.dll (+ ViceHook.lib, the import library plugins link to)
add_library(ViceHook SHARED src/core.cpp src/overlay.cpp src/console.cpp src/trace.cpp src/input.cpp src/spawn.cpp src/flow.cpp src/patterns.cpp src/vehparts.cpp
  src/version.rc)
target_include_directories(ViceHook PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(ViceHook PRIVATE minhook psapi)
target_compile_options(ViceHook PRIVATE /W4 /EHa)
# Its build (getHookBuild, the first line of ViceHook.log): the commit (--exclude=*: never a tag, which release.ps1
# makes after the build), and "release" only when tools/release.ps1 configures with -DVICEHOOK_RELEASE=ON (then OFF).
# shortcut: taken when CMake configures, so a build after a later commit or edit names the old one until CMake
# configures again; release.ps1 always does. Move it to a build step if dev builds are handed out.
option(VICEHOOK_RELEASE "Name ViceHook.dll a release build (tools/release.ps1 sets it)" OFF)
# Only when this folder is the top of its own checkout: git walks up to any repository around a tree that has none (a
# copy vendored into another project, a source zip unpacked inside a checkout), whose commit isn't ViceHook's.
execute_process(COMMAND git rev-parse --show-prefix WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
  RESULT_VARIABLE VH_GIT OUTPUT_VARIABLE VH_PREFIX OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(VH_GIT EQUAL 0 AND VH_PREFIX STREQUAL "")
  execute_process(COMMAND git describe --always --dirty --exclude=* WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE VH_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
if(NOT VH_COMMIT)
  set(VH_COMMIT unknown)  # no git, or not ViceHook's own checkout
endif()
target_compile_definitions(ViceHook PRIVATE VH_COMMIT="${VH_COMMIT}")
if(VICEHOOK_RELEASE)
  target_compile_definitions(ViceHook PRIVATE VH_RELEASE=1)
endif()

# Kerosene's build: the loader for a layer with no mods folder of its own (larp, Nerr, VODKA). xinput1_4.dll beside the
# layer's program hands every XInput call on to the system's and loads ViceHook.dll from the mods folder
# (loader/xinput1_4.cpp; VODKA: only the mods folder beside vodka.exe). Kerosene's build_vicehook_only.cmd builds this
# and ViceHook, nothing else: ViceMenu is not part of Kerosene.
add_library(ViceHookLoader SHARED loader/xinput1_4.cpp loader/xinput1_4.def loader/xinput1_4.rc)
target_include_directories(ViceHookLoader PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
set_target_properties(ViceHookLoader PROPERTIES OUTPUT_NAME xinput1_4)
target_compile_options(ViceHookLoader PRIVATE /W4)

# The bundled cheat menu: ViceMenu.asi
add_library(ViceMenu SHARED menu/menu.cpp menu/luahost.cpp menu/version.rc)
target_include_directories(ViceMenu PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
# ViceHook.dll is delay-loaded: under an older ViceHook.dll, or another project's build, ViceMenu still loads and says
# what that DLL lacks (menu.cpp, DllMain). A plain import fails the load with Windows error 127, and nothing shows in game.
target_link_libraries(ViceMenu PRIVATE ViceHook lua54 delayimp)
target_link_options(ViceMenu PRIVATE /DELAYLOAD:ViceHook.dll)
set_target_properties(ViceMenu PROPERTIES SUFFIX ".asi")
target_compile_options(ViceMenu PRIVATE /W4 /bigobj /utf-8)  # /utf-8: the zh-CN strings
target_compile_definitions(ViceMenu PRIVATE _CRT_SECURE_NO_WARNINGS)

# Release zip layout: bin/ (drop-in files) and SDK/ (headers + import library)
install(TARGETS ViceHook RUNTIME DESTINATION bin ARCHIVE DESTINATION SDK/lib)
install(TARGETS ViceMenu RUNTIME DESTINATION bin)
install(DIRECTORY sdk/inc/ DESTINATION SDK/inc)
install(FILES README.md CHANGELOG.md LICENSE NOTICE.md docs/lua-api.md DESTINATION .)
# The manual the README links to, under the same docs/ paths
install(FILES docs/INSTALL.md docs/VICEMENU.md docs/CONSOLE.md docs/PLUGINS.md docs/SHIPPING.md docs/BUILDING.md
              docs/TEST-LOG.md docs/COMPAT.md docs/NEW-BUILD.md DESTINATION docs)
install(FILES installer/install.ps1 installer/install.bat DESTINATION .)  # finds each layer's mods folder

# Offline check against a game dump: build/Release/selftest.exe <game_scarlett_master.exe>
# (without an argument: the console's argument parser only)
add_executable(selftest tests/selftest.cpp src/overlay.cpp src/console.cpp src/trace.cpp src/input.cpp src/spawn.cpp src/flow.cpp src/patterns.cpp src/vehparts.cpp)
target_link_libraries(selftest PRIVATE minhook psapi)
target_compile_options(selftest PRIVATE /EHa)

# Plugin loading and hot reload with a stand-in plugin: build/Release/reloadtest.exe build/Release/testplugin.asi
add_library(testplugin SHARED tests/testplugin.cpp)
set_target_properties(testplugin PROPERTIES SUFFIX ".asi")
add_executable(reloadtest tests/reloadtest.cpp src/overlay.cpp src/console.cpp src/trace.cpp src/input.cpp src/spawn.cpp src/flow.cpp src/patterns.cpp)
target_link_libraries(reloadtest PRIVATE minhook psapi)
target_compile_options(reloadtest PRIVATE /EHa)

# Spawning experiments in game (docs/SPAWNING.md): copy build/Release/SpawnLab.asi into the mods folder, then reload
add_library(SpawnLab SHARED tests/spawnlab.cpp)
target_link_libraries(SpawnLab PRIVATE ViceHook)
set_target_properties(SpawnLab PROPERTIES SUFFIX ".asi")

# ViceMenu's ini, key names and search (menu/settings.h): build/Release/settingstest.exe
add_executable(settingstest tests/settingstest.cpp)
target_compile_options(settingstest PRIVATE /W4)

# Renders a sample draw list (rects, text, an image, notifications) to overlaytest.png
add_executable(overlaytest tests/overlaytest.cpp)
target_compile_options(overlaytest PRIVATE /EHa)

# The overlay's changed-part logic on its own (src/overlay_dirty.h), on random draw lists: build/Release/dirtytest.exe
add_executable(dirtytest tests/dirtytest.cpp)

# Lua mods without the game (menu/luahost.cpp with a stand-in game): load, reload, a failing mod, the sandbox.
# build/Release/luatest.exe
add_executable(luatest tests/luatest.cpp menu/luahost.cpp)
target_link_libraries(luatest PRIVATE lua54)
target_compile_options(luatest PRIVATE /W4 /utf-8)
target_compile_definitions(luatest PRIVATE _CRT_SECURE_NO_WARNINGS)

# ViceMenu under ViceHook 0.2.0's 19 exports (plus two test hooks, to run its script and press keys), under a DLL
# that isn't ViceHook, and with no ViceHook.dll: build/Release/oldhost.exe
# The stand-ins are not named ViceHook here (a second ViceHook.lib in build/Release would replace the real one):
# oldhost.exe copies each in as ViceHook.dll. oldhostvh_nolog lacks logLine as well.
add_library(oldhostvh SHARED tests/oldhostvh.cpp)
add_library(oldhostvh_nolog SHARED tests/oldhostvh.cpp)
target_compile_definitions(oldhostvh_nolog PRIVATE OLDHOST_NO_LOGLINE)
add_executable(oldhost tests/oldhost.cpp)
target_compile_options(oldhost PRIVATE /W4)

# The installer against made-up mods folders, with these stand-ins for other projects' ViceHook.dll:
# powershell -NoProfile -ExecutionPolicy Bypass -File tests/installtest.ps1 build/Release
foreach(fake fork lean newer other vise)
  add_library(fakehook_${fake} SHARED tests/fakehook.c)
endforeach()
target_compile_definitions(fakehook_fork PRIVATE FAKE_VERSION=0x304 FAKE_KEROSENE FAKE_PADSTATE)
target_compile_definitions(fakehook_lean PRIVATE FAKE_VERSION=0x302 FAKE_PADSTATE)
target_compile_definitions(fakehook_newer PRIVATE FAKE_VERSION=0x7F0000)
target_compile_definitions(fakehook_other PRIVATE FAKE_OTHER)
target_compile_definitions(fakehook_vise PRIVATE FAKE_VERSION=0x600 FAKE_VISE)

# The site's native database page, build/natives.html: made again whenever the NativeDB or the script changes.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(OUTPUT ${CMAKE_BINARY_DIR}/natives.html
  COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/tools/nativedb_page.py ${CMAKE_BINARY_DIR}/natives.html
  DEPENDS ${CMAKE_SOURCE_DIR}/data/natives-1794606036.json ${CMAKE_SOURCE_DIR}/tools/nativedb_page.py
  COMMENT "Native database page")
add_custom_target(nativedb_page ALL DEPENDS ${CMAKE_BINARY_DIR}/natives.html)
