cmake_minimum_required(VERSION 3.20)
project(input_mkb_tuning_test C)

if(WIN32)
    message(FATAL_ERROR "The SDL MKB input layer is POSIX-only")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
find_package(SDL2 REQUIRED)
find_package(Threads REQUIRED)
enable_testing()

add_executable(input_mkb_tuning_test
    test_main.c
    ../../src/input/mkb_input_sdl.c
    ../../src/input/xinput_device.c)
target_include_directories(input_mkb_tuning_test PRIVATE
    ../../src/input
    ../../src)
target_link_libraries(input_mkb_tuning_test PRIVATE SDL2::SDL2 Threads::Threads m)

add_test(NAME input_mkb_tuning COMMAND input_mkb_tuning_test)
