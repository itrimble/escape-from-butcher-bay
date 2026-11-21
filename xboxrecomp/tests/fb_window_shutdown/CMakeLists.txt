cmake_minimum_required(VERSION 3.20)
project(fb_window_shutdown_test C)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
find_package(Threads REQUIRED)

add_executable(fb_window_shutdown_test
    test_main.c
    ../../src/video/fb_present_sdl.c)
target_include_directories(fb_window_shutdown_test PRIVATE
    ../../src ../../src/input ../../include)
target_link_libraries(fb_window_shutdown_test PRIVATE PkgConfig::SDL2 Threads::Threads)

enable_testing()
add_test(NAME fb_window_shutdown COMMAND fb_window_shutdown_test)
set_tests_properties(fb_window_shutdown PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=dummy;RECOMP_FB_WINDOW=1;RECOMP_HEADLESS=0"
    TIMEOUT 5)
