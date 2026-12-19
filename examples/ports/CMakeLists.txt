cmake_minimum_required(VERSION 3.21)
project(Ports C CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "ViceHook plugins are x64 only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # no VC++ redist needed

# The SDK folder of a ViceHook release zip; here the repository's own copy.
set(VICEHOOK_SDK "${CMAKE_SOURCE_DIR}/../../template/SDK" CACHE PATH "ViceHook SDK folder (inc/ and lib/)")
# The MIT headers for VISE's and ScriptHook VI's plugin tables, for the "before" plugins.
set(COMPAT "${CMAKE_SOURCE_DIR}/../../sdk/compat")

function(plugin name)
  add_library(${name} SHARED ${ARGN})
  set_target_properties(${name} PROPERTIES SUFFIX ".asi")
  target_compile_definitions(${name} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(${name} PRIVATE /W4 /WX /utf-8)
endfunction()

# Before: as written for VISE and for ScriptHook VI. ViceHook runs both as they are.
plugin(vise-hop before/vise-hop.c)
target_include_directories(vise-hop PRIVATE "${COMPAT}/vise")
plugin(shvi-hop before/shvi-hop.c)
target_include_directories(shvi-hop PRIVATE "${COMPAT}/shvi")

# After: on ViceHook's own API.
foreach(name hop menu-demo)
  plugin(${name} after/${name}.cpp)
  target_include_directories(${name} PRIVATE "${VICEHOOK_SDK}/inc")
  target_link_libraries(${name} PRIVATE "${VICEHOOK_SDK}/lib/ViceHook.lib")
endforeach()
