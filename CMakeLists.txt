cmake_minimum_required(VERSION 3.20)
project(EscapeFromButcherBay C)
include(CTest)
if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/xboxrecomp" CACHE PATH
    "Path to the xboxrecomp toolkit")

if(BUILD_TESTING)
    enable_language(CXX)
    add_executable(test_vsh_light tests/test_vsh_light.cpp)
    target_include_directories(test_vsh_light PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src ${XBOXRECOMP_DIR}/src/kernel)
    add_test(NAME vsh_light COMMAND test_vsh_light)
    add_executable(test_warp_guest_string tests/test_warp_guest_string.c)
    target_include_directories(test_warp_guest_string PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    add_test(NAME warp_guest_string COMMAND test_warp_guest_string)
    add_executable(test_warp_scene_signal tests/test_warp_scene_signal.c)
    target_include_directories(test_warp_scene_signal PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    add_test(NAME warp_scene_signal COMMAND test_warp_scene_signal)
    add_executable(test_recomp_hook tests/test_recomp_hook.c ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp_hook.c)
    target_include_directories(test_recomp_hook PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    add_test(NAME recomp_hook COMMAND test_recomp_hook)

    add_library(test_plugin_mod MODULE tests/test_plugin_mod.c)
    target_include_directories(test_plugin_mod PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    set_target_properties(test_plugin_mod PROPERTIES
        PREFIX "" OUTPUT_NAME "test_plugin_mod"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/testmods")
    add_library(test_plugin_bad MODULE tests/test_plugin_bad.c)
    set_target_properties(test_plugin_bad PROPERTIES
        PREFIX "" OUTPUT_NAME "test_plugin_bad"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/testmods")
    if(APPLE)
        set_target_properties(test_plugin_mod test_plugin_bad PROPERTIES SUFFIX ".dylib")
    else()
        set_target_properties(test_plugin_mod test_plugin_bad PROPERTIES SUFFIX ".so")
    endif()

    add_executable(test_mod_overlay tests/test_mod_overlay.c src/mod_overlay.c src/mod_catalog.c)
    target_include_directories(test_mod_overlay PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    add_test(NAME mod_overlay COMMAND test_mod_overlay)
    add_executable(test_mod_plugin tests/test_mod_plugin.c src/mod_plugin.c)
    target_include_directories(test_mod_plugin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_mod_plugin PRIVATE ${CMAKE_DL_LIBS})
    target_compile_definitions(test_mod_plugin PRIVATE
        TEST_PLUGIN_DIR="${CMAKE_CURRENT_BINARY_DIR}/testmods")
    add_test(NAME mod_plugin COMMAND test_mod_plugin)
    if(APPLE)
        add_executable(test_rt_visibility tests/test_rt_visibility.mm)
        target_compile_options(test_rt_visibility PRIVATE -fobjc-arc)
        target_link_libraries(test_rt_visibility PRIVATE "-framework Metal" "-framework Foundation")
        add_test(NAME rt_visibility COMMAND test_rt_visibility ${CMAKE_CURRENT_SOURCE_DIR}/src/nv2a_metal_rt.mm)
        set_tests_properties(rt_visibility PROPERTIES SKIP_RETURN_CODE 77)
        add_executable(test_rt_record tests/test_rt_record.mm src/nv2a_vsh_msl.c ${XBOXRECOMP_DIR}/src/kernel/nv2a_vsh_interp.c)
        target_include_directories(test_rt_record PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${XBOXRECOMP_DIR}/src/kernel)
        target_compile_options(test_rt_record PRIVATE -fobjc-arc)
        target_link_libraries(test_rt_record PRIVATE "-framework Metal" "-framework Foundation")
        add_test(NAME rt_record COMMAND test_rt_record)
        set_tests_properties(rt_record PROPERTIES SKIP_RETURN_CODE 77)
        add_executable(test_metal_seed tests/test_metal_seed.mm)
        target_compile_options(test_metal_seed PRIVATE -fobjc-arc)
        target_link_libraries(test_metal_seed PRIVATE "-framework Metal" "-framework Foundation")
        add_test(NAME metal_seed COMMAND test_metal_seed)
        set_tests_properties(metal_seed PROPERTIES SKIP_RETURN_CODE 77)
        add_executable(test_metal_depth_copy tests/test_metal_depth_copy.mm)
        target_compile_options(test_metal_depth_copy PRIVATE -fobjc-arc)
        target_link_libraries(test_metal_depth_copy PRIVATE "-framework Metal" "-framework Foundation")
        add_test(NAME metal_depth_copy COMMAND test_metal_depth_copy)
        set_tests_properties(metal_depth_copy PROPERTIES SKIP_RETURN_CODE 77)
    endif()
endif()

option(RECOMP_RUNTIME_ASAN "Instrument the native runtime with AddressSanitizer" OFF)
option(RECOMP_CALL_PROFILE "Compile the opt-in direct-call bitmap profiler" OFF)
if(RECOMP_RUNTIME_ASAN)
    # The toolkit contains native allocation, USB, I/O and GPU boundaries.
    # Keep lifted guest code uninstrumented so a diagnostic build fits on-device.
    set(RECOMP_ASAN_FLAGS -fsanitize=address -fno-omit-frame-pointer)
    get_directory_property(RECOMP_ORIGINAL_COMPILE_OPTIONS COMPILE_OPTIONS)
    add_compile_options(${RECOMP_ASAN_FLAGS})
    add_link_options(-fsanitize=address)
endif()

add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

if(BUILD_TESTING)
    add_executable(test_kernel_inline_thread
        ${XBOXRECOMP_DIR}/tests/kernel_inline_thread/test_main.c)
    target_include_directories(test_kernel_inline_thread PRIVATE
        ${XBOXRECOMP_DIR}/src/kernel)
    target_link_libraries(test_kernel_inline_thread PRIVATE xboxrecomp)
    add_test(NAME kernel_inline_thread
        COMMAND test_kernel_inline_thread
            ${XBOXRECOMP_DIR}/tools/conformance/test.xbe)
endif()

if(RECOMP_RUNTIME_ASAN)
    set_property(DIRECTORY PROPERTY COMPILE_OPTIONS "${RECOMP_ORIGINAL_COMPILE_OPTIONS}")
    set_property(SOURCE src/main.c src/recomp_manual.c src/recomp_ui.c
        src/nv2a_gl.c APPEND PROPERTY COMPILE_OPTIONS ${RECOMP_ASAN_FLAGS})
endif()

file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "src/recomp/gen/*.c")

# The guest display interrupt and the main thread run on different host
# threads. Route the direct dequeue and its nested wait through the same
# lock as the vblank and pushbuffer callbacks. Preserve the lifted body.
set(PRESENT_CHUNK "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen/recomp_0032.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PRESENT_CHUNK}")
file(READ "${PRESENT_CHUNK}" PRESENT_CODE)
set(PRESENT_DEQUEUE "void sub_00242570(void)\n{")
set(PRESENT_WAIT "PUSH32(esp, 0x002425A4u); RECOMP_ABI_CALL(0x00242500u, sub_00242500);")
string(FIND "${PRESENT_CODE}" "${PRESENT_DEQUEUE}" PRESENT_DEQUEUE_INDEX)
string(FIND "${PRESENT_CODE}" "${PRESENT_WAIT}" PRESENT_WAIT_INDEX)
if(PRESENT_DEQUEUE_INDEX LESS 0 OR PRESENT_WAIT_INDEX LESS 0)
    message(FATAL_ERROR "The lifted present queue layout changed. Update its synchronization hooks.")
endif()
string(REPLACE "${PRESENT_DEQUEUE}"
    "extern void recomp_present_wait_unlocked(void);\nvoid sub_00242570_body(void)\n{"
    PRESENT_CODE "${PRESENT_CODE}")
string(REPLACE "${PRESENT_WAIT}"
    "PUSH32(esp, 0x002425A4u); RECOMP_ABI_CALL(0x00242500u, recomp_present_wait_unlocked);"
    PRESENT_CODE "${PRESENT_CODE}")
# The swap-chain reset rebuilds the free and ready lists. Wrap it so the
# vblank retirement cannot interleave with that rebuild.
set(PRESENT_RESET "void sub_00240B00(void)\n{")
string(FIND "${PRESENT_CODE}" "${PRESENT_RESET}" PRESENT_RESET_INDEX)
if(PRESENT_RESET_INDEX LESS 0)
    message(FATAL_ERROR "The lifted swap-chain reset changed. Update its synchronization hook.")
endif()
string(REPLACE "${PRESENT_RESET}" "void sub_00240B00_body(void)\n{"
    PRESENT_CODE "${PRESENT_CODE}")
set(PRESENT_SPIN "loc_00242530: ;\n    eax = MEM32(0x55C450);")
string(FIND "${PRESENT_CODE}" "${PRESENT_SPIN}" PRESENT_SPIN_INDEX)
if(PRESENT_SPIN_INDEX LESS 0)
    message(FATAL_ERROR "The lifted retired-frame spin changed. Update its yield hook.")
endif()
string(REPLACE "${PRESENT_SPIN}"
    "loc_00242530: ;\n    { extern void recomp_present_spin_yield(void); recomp_present_spin_yield(); }\n    eax = MEM32(0x55C450);"
    PRESENT_CODE "${PRESENT_CODE}")
set(PRESENT_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/recomp_0032_queue.c")
file(CONFIGURE OUTPUT "${PRESENT_OUTPUT}" CONTENT "${PRESENT_CODE}" @ONLY)
list(REMOVE_ITEM RECOMP_GEN_SOURCES "${PRESENT_CHUNK}")
list(APPEND RECOMP_GEN_SOURCES "${PRESENT_OUTPUT}")

# Phase 5.1: Direct XPP XInput* HLE overrides (bypasses OHCI USB polling and
# eliminates the 1-in-3 OHCI interrupt-lost hang). Preserve lifted bodies for
# RECOMP_NO_XPP_HLE=1 fallback.
set(XPP_CHUNK "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen/recomp_0098.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${XPP_CHUNK}")
file(READ "${XPP_CHUNK}" XPP_CODE)
foreach(_xpp_fn IN ITEMS sub_004E7754 sub_004E7718 sub_004E7759
                           sub_004E7C36 sub_004E7C8C sub_004E7C98 sub_004E7D0B)
    set(_xpp_def "void ${_xpp_fn}(void)\n{")
    string(FIND "${XPP_CODE}" "${_xpp_def}" _xpp_idx)
    if(_xpp_idx LESS 0)
        message(FATAL_ERROR "XPP function ${_xpp_fn} not found in recomp_0098.c")
    endif()
    string(REPLACE "${_xpp_def}" "void ${_xpp_fn}_body(void)\n{" XPP_CODE "${XPP_CODE}")
endforeach()
set(XPP_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/recomp_0098_xpp.c")
file(CONFIGURE OUTPUT "${XPP_OUTPUT}" CONTENT "${XPP_CODE}" @ONLY)
list(REMOVE_ITEM RECOMP_GEN_SOURCES "${XPP_CHUNK}")
list(APPEND RECOMP_GEN_SOURCES "${XPP_OUTPUT}")

# Phase 5.2: Non-blocking PFB write-combine flush (sub_004B6210) on cache-coherent
# host unified RAM. Avoids 30k/s CPU<->NV2A thread ping-pong stalls while keeping
# sub_004B6210_body for RECOMP_NO_PFB_FAST=1 fallback.
set(PFB_CHUNK "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen/recomp_0095.c")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PFB_CHUNK}")
file(READ "${PFB_CHUNK}" PFB_CODE)
set(PFB_DEF "void sub_004B6210(void)\n{")
string(FIND "${PFB_CODE}" "${PFB_DEF}" PFB_IDX)
if(PFB_IDX LESS 0)
    message(FATAL_ERROR "sub_004B6210 not found in recomp_0095.c")
endif()
string(REPLACE "${PFB_DEF}" "void sub_004B6210_body(void)\n{" PFB_CODE "${PFB_CODE}")
set(PFB_OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/recomp_0095_pfb.c")
file(CONFIGURE OUTPUT "${PFB_OUTPUT}" CONTENT "${PFB_CODE}" @ONLY)
list(REMOVE_ITEM RECOMP_GEN_SOURCES "${PFB_CHUNK}")
list(APPEND RECOMP_GEN_SOURCES "${PFB_OUTPUT}")

add_executable(EscapeFromButcherBay
    src/main.c
    src/mod_overlay.c
    src/mod_catalog.c
    src/mod_manager.c
    src/mod_manager_sdl.c
    src/awesome_fx_grade.c
    src/nv2a_render_config.c
    src/recomp_hook.c
    src/recomp_mod_hooks.c
    src/efbb_mod_api.c
    src/mod_plugin.c
    src/recomp_manual.c
    src/warp_hotkeys.c
    src/warp_probe.c
    src/recomp_ui.c
    src/recomp_missing_entries.c
    ${RECOMP_GEN_SOURCES}
)

# Out-of-tree code mods use the public API and shared guest offsets without
# linking against the game.
add_library(dutch_angle MODULE mods/dutch-angle/dutch_angle.c)
target_include_directories(dutch_angle PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/mods/include)
target_link_libraries(dutch_angle PRIVATE m)
set_target_properties(dutch_angle PROPERTIES
    PREFIX ""
    OUTPUT_NAME "dutch_angle"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/mods/dutch-angle")
if(APPLE)
    set_target_properties(dutch_angle PROPERTIES SUFFIX ".dylib")
else()
    set_target_properties(dutch_angle PROPERTIES SUFFIX ".so")
endif()

add_library(widescreen_16x10 MODULE mods/widescreen-16x10/widescreen_16x10.c)
target_include_directories(widescreen_16x10 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/mods/include)
target_link_libraries(widescreen_16x10 PRIVATE m)
set_target_properties(widescreen_16x10 PROPERTIES
    PREFIX ""
    OUTPUT_NAME "widescreen_16x10"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/mods/widescreen-16x10")
if(APPLE)
    set_target_properties(widescreen_16x10 PROPERTIES SUFFIX ".dylib")
else()
    set_target_properties(widescreen_16x10 PROPERTIES SUFFIX ".so")
endif()

add_library(ultrawide_235 MODULE mods/ultrawide-235/ultrawide_235.c)
target_include_directories(ultrawide_235 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(ultrawide_235 PRIVATE m)
set_target_properties(ultrawide_235 PROPERTIES
    PREFIX ""
    OUTPUT_NAME "ultrawide_235"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/mods/ultrawide-235")
if(APPLE)
    set_target_properties(ultrawide_235 PROPERTIES SUFFIX ".dylib")
else()
    set_target_properties(ultrawide_235 PROPERTIES SUFFIX ".so")
endif()

add_library(awesome_fx MODULE mods/awesome-fx/awesome_fx.c)
target_include_directories(awesome_fx PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
set_target_properties(awesome_fx PROPERTIES
    PREFIX ""
    OUTPUT_NAME "awesome_fx"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/mods/awesome-fx")
if(APPLE)
    set_target_properties(awesome_fx PROPERTIES SUFFIX ".dylib")
else()
    set_target_properties(awesome_fx PROPERTIES SUFFIX ".so")
endif()

add_library(shoulder_cam MODULE mods/shoulder-cam/shoulder_cam.c)
target_include_directories(shoulder_cam PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/mods/include)
target_link_libraries(shoulder_cam PRIVATE m)
set_target_properties(shoulder_cam PROPERTIES
    PREFIX ""
    OUTPUT_NAME "shoulder_cam"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/mods/shoulder-cam")
if(APPLE)
    set_target_properties(shoulder_cam PROPERTIES SUFFIX ".dylib")
else()
    set_target_properties(shoulder_cam PROPERTIES SUFFIX ".so")
endif()

target_link_libraries(EscapeFromButcherBay PRIVATE xboxrecomp m)
target_include_directories(EscapeFromButcherBay PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen
    ${XBOXRECOMP_DIR}/include
)

# Generated chunks are large. -O1 keeps a single compile inside 8 GB.
target_compile_options(EscapeFromButcherBay PRIVATE
    -O1 -fno-strict-aliasing -Wno-unused-parameter -Wno-unused-function
)

if(RECOMP_CALL_PROFILE)
    target_sources(EscapeFromButcherBay PRIVATE src/recomp_profile.c)
    target_compile_definitions(EscapeFromButcherBay PRIVATE RECOMP_CALL_PROFILE=1)
endif()

# Linux: surfaceless GLES 3 via EGL. macOS: CGL OpenGL 4.1. The guest
# pushbuffer path is the same file either way.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" OR CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        if(APPLE)
            pkg_check_modules(NV2A_GL QUIET IMPORTED_TARGET epoxy)
        else()
            pkg_check_modules(NV2A_GL QUIET IMPORTED_TARGET egl epoxy)
        endif()
        if(NV2A_GL_FOUND)
            target_sources(EscapeFromButcherBay PRIVATE src/nv2a_gl.c src/nv2a_vsh_glsl.c)
            set_property(SOURCE src/main.c APPEND PROPERTY
                COMPILE_DEFINITIONS HAVE_NV2A_GL)
            set_property(SOURCE src/main.c src/nv2a_gl.c src/nv2a_vsh_glsl.c APPEND PROPERTY
                INCLUDE_DIRECTORIES "${XBOXRECOMP_DIR}/src/kernel")
            # Line tables for profiling; no change to generated code.
            set_property(SOURCE src/nv2a_gl.c src/nv2a_vsh_glsl.c APPEND PROPERTY COMPILE_OPTIONS -g -O2)
            target_link_libraries(EscapeFromButcherBay PRIVATE PkgConfig::NV2A_GL)
            if(APPLE)
                target_link_libraries(EscapeFromButcherBay PRIVATE "-framework OpenGL")
            endif()
        endif()
    endif()
endif()

# Native macOS Metal NV2A backend + 4K MTLFXSpatialScaler + triple-buffered CAMetalLayer
# + optional Hybrid Metal Ray-Traced Shadow Pass.
if(APPLE)
    target_sources(EscapeFromButcherBay PRIVATE
        src/nv2a_vsh_msl.c
        src/nv2a_combiner_msl.c
        src/nv2a_glyphs.mm
        src/mod_manager_draw.mm
        src/nv2a_metal.mm
        src/nv2a_metal_rt.mm
        src/metal_present.mm
    )
    set_property(SOURCE src/main.c src/warp_hotkeys.c APPEND PROPERTY
        COMPILE_DEFINITIONS HAVE_NV2A_METAL)
    set_property(SOURCE src/nv2a_metal.mm APPEND PROPERTY
        COMPILE_DEFINITIONS HAVE_NV2A_METAL_RT)
    set_property(SOURCE src/main.c src/warp_hotkeys.c src/nv2a_vsh_msl.c src/nv2a_combiner_msl.c
        src/nv2a_glyphs.mm src/nv2a_metal.mm src/nv2a_metal_rt.mm src/metal_present.mm APPEND PROPERTY
        INCLUDE_DIRECTORIES "${XBOXRECOMP_DIR}/src/kernel" "${XBOXRECOMP_DIR}/src/input")
    set_property(SOURCE src/nv2a_render_config.c src/nv2a_vsh_msl.c
        src/nv2a_combiner_msl.c APPEND PROPERTY COMPILE_OPTIONS -g -O2)
    set_property(SOURCE src/nv2a_glyphs.mm src/mod_manager_draw.mm src/nv2a_metal.mm src/nv2a_metal_rt.mm src/metal_present.mm APPEND PROPERTY
        COMPILE_OPTIONS -g -O2 -std=c++17 -fobjc-arc)
    add_executable(dump_mod_manager tools/mac/dump_mod_manager.mm src/mod_manager_draw.mm
        src/mod_catalog.c src/mod_overlay.c src/awesome_fx_grade.c)
    target_include_directories(dump_mod_manager PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    set_property(SOURCE tools/mac/dump_mod_manager.mm APPEND PROPERTY
        COMPILE_OPTIONS -fobjc-arc)
    target_link_libraries(dump_mod_manager PRIVATE
        "-framework Cocoa" "-framework CoreText" "-framework ImageIO" "-framework CoreGraphics"
        "-lc++")
    target_link_libraries(EscapeFromButcherBay PRIVATE
        "-framework Metal"
        "-framework MetalFX"
        "-framework QuartzCore"
        "-framework Cocoa"
        "-framework CoreText"
    )
endif()
