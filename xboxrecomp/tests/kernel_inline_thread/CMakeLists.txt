cmake_minimum_required(VERSION 3.20)
project(kernel_inline_thread_test C)
# Cross-platform. The exhausted-pool fallback runs the worker on the calling
# thread; this drives that path through the ordinal 255 thunk.
set(CMAKE_C_STANDARD 11)
add_subdirectory(../.. runtime)
add_executable(kernel_inline_thread_test test_main.c)
target_include_directories(kernel_inline_thread_test PRIVATE ../../src/kernel)
target_link_libraries(kernel_inline_thread_test PRIVATE xboxrecomp)
enable_testing()
set(XBE ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/conformance/test.xbe)
add_test(NAME kernel_inline_thread COMMAND kernel_inline_thread_test ${XBE})
