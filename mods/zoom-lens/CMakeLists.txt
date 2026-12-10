# Zoom Lens, built as a standalone MODULE that links no game symbols.
#
#   cmake -S mods/zoom-lens -B build/mods-zoom-lens
#   cmake --build build/mods-zoom-lens
#
# The plugin includes only src/efbb_mod_api.h; every game-facing operation
# arrives through the EfbbModApi struct at load time.
cmake_minimum_required(VERSION 3.20)
project(zoom_lens C)

add_library(zoom_lens MODULE zoom_lens.c)
target_include_directories(zoom_lens PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../include")
target_compile_features(zoom_lens PRIVATE c_std_11)
set_target_properties(zoom_lens PROPERTIES
    PREFIX ""
    OUTPUT_NAME zoom_lens)
if(APPLE)
    set_target_properties(zoom_lens PROPERTIES SUFFIX ".dylib")
else()
    set_target_properties(zoom_lens PROPERTIES SUFFIX ".so")
endif()
