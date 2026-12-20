# The plugin simulator: vhsim.exe and its stand-in ViceHook.dll, both in build/vhsim. From a plugin's CMakeLists:
#   add_subdirectory(SDK/sim)
# then: build/vhsim/vhsim.exe build/Release/MyPlugin.asi --select "My plugin/Heal me" --expect "toast: My plugin: healed"
# See README.md here.
add_library(vhsim_vicehook SHARED vhsim.cpp)
add_executable(vhsim run.cpp)
foreach(t vhsim_vicehook vhsim)
  # $<0:> keeps Visual Studio from adding a Release/ folder: the two must sit side by side
  set_target_properties(${t} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/vhsim$<0:>"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/vhsim/lib$<0:>"
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  target_compile_features(${t} PRIVATE cxx_std_17)
  target_compile_definitions(${t} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endforeach()
set_target_properties(vhsim_vicehook PROPERTIES OUTPUT_NAME ViceHook)
add_dependencies(vhsim vhsim_vicehook)
