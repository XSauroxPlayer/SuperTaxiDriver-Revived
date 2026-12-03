cmake_minimum_required(VERSION 3.24)
project(supertaxi_wrapper C)
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
  message(FATAL_ERROR "The game is 32-bit: configure with -A Win32")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Diagnostic proxy: logs every DirectDraw / Direct3D call and passes it to the system ddraw.dll.
add_library(ddraw_logger SHARED src/logger_main.c src/hook.c src/log.c src/iat.c src/input.c src/ddraw.def)
set_target_properties(ddraw_logger PROPERTIES OUTPUT_NAME ddraw RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/logger ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/logger)
target_compile_definitions(ddraw_logger PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(ddraw_logger PRIVATE /W3 /utf-8)
target_link_libraries(ddraw_logger PRIVATE dxguid psapi)

# Our own DirectDraw + Direct3D (on Direct3D 11) and Direct3D Retained Mode, and the game hooks: the ddraw.dll that
# goes next to STDriver.exe.
add_library(ddraw SHARED src/dd_main.c src/game.c src/lang.c src/cdaudio.c src/dsound_fix.c src/ddraw.c src/surface.c src/d3d.c src/raster.c src/gpu.c
            src/present.c src/input.c src/log.c src/hook.c src/iat.c
            src/rm/rm_main.c src/rm/rm_frame.c src/rm/rm_mesh.c src/rm/rm_render.c src/impl.def)
set_target_properties(ddraw PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw)
target_compile_definitions(ddraw PRIVATE WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(ddraw PRIVATE /W3 /utf-8 /fp:fast)
target_link_libraries(ddraw PRIVATE dxguid psapi d3d11 winmm)

# d3drm.dll: forwards Direct3DRMCreate and the vector functions to ddraw.dll.
add_library(d3drm SHARED src/rm/d3drm_fwd.c)
set_target_properties(d3drm PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/d3drm)
target_compile_definitions(d3drm PRIVATE WIN32_LEAN_AND_MEAN)
add_dependencies(d3drm ddraw)

# SuperTaxiDriver.exe: the language choice, then STDriver.exe.
add_executable(launcher WIN32 ../launcher/launcher.c ../launcher/launcher.manifest)
set_target_properties(launcher PROPERTIES OUTPUT_NAME SuperTaxiDriver RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/ddraw)
target_compile_definitions(launcher PRIVATE UNICODE _UNICODE)
target_compile_options(launcher PRIVATE /W3 /utf-8)
target_link_libraries(launcher PRIVATE comctl32 shell32)
