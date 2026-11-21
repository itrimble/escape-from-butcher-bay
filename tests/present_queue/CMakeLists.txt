cmake_minimum_required(VERSION 3.20)
project(present_queue_test C)
set(CMAKE_C_STANDARD 11)
find_package(Threads REQUIRED)

add_executable(present_queue_test test_main.c ../../src/recomp_manual.c)
target_link_libraries(present_queue_test PRIVATE Threads::Threads)

enable_testing()
add_test(NAME present_queue COMMAND present_queue_test)
set_tests_properties(present_queue PROPERTIES TIMEOUT 5)
