cmake_minimum_required(VERSION 3.21)
project(PhoneApp CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "ViceHook plugins are x64 only")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # no VC++ redist needed

# The SDK folder of a ViceHook release zip; here the repository's own copy.
set(VICEHOOK_SDK "${CMAKE_SOURCE_DIR}/../../template/SDK" CACHE PATH "ViceHook SDK folder (inc/ and lib/)")

add_library(PhoneApp SHARED src/plugin.cpp)
set_target_properties(PhoneApp PROPERTIES SUFFIX ".asi")
target_include_directories(PhoneApp PRIVATE "${VICEHOOK_SDK}/inc")
target_link_libraries(PhoneApp PRIVATE "${VICEHOOK_SDK}/lib/ViceHook.lib")
target_compile_definitions(PhoneApp PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(PhoneApp PRIVATE /W4 /WX /utf-8)
