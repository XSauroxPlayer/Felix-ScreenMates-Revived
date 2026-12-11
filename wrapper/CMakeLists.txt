cmake_minimum_required(VERSION 3.24)
project(felix_screenmates_revived C)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The game is 32-bit: configure with -A Win32")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Our winmm.dll: goes next to BRISCOLA.EXE, which loads it from its own folder.
add_library(winmm SHARED src/main.c src/system.c src/screen.c src/log.c src/winmm_fwd.c src/winmm.def)
target_compile_definitions(winmm PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS _WIN32_WINNT=0x0A00 WINVER=0x0A00)
target_compile_options(winmm PRIVATE /W3 /utf-8)
target_link_libraries(winmm PRIVATE user32 gdi32 advapi32 dwmapi)

# Test tool: runs a program on a hidden desktop of its own (tools/run_test.ps1).
add_executable(deskrun ../tools/deskrun.c)
target_compile_definitions(deskrun PRIVATE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(deskrun PRIVATE user32 gdi32)
