# Trailer Director, built as a standalone MODULE that links no game symbols.
#
#   cmake -S mods/trailer-director -B build/mods-trailer-director
#   cmake --build build/mods-trailer-director
#
# Uses only src/efbb_mod_api.h and mods/include/efbb_game_offsets.h; every
# game-facing operation arrives through EfbbModApi at load time.
cmake_minimum_required(VERSION 3.20)
project(trailer_director C)

add_library(trailer_director MODULE trailer_director.c)
target_include_directories(trailer_director PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../src"
    "${CMAKE_CURRENT_SOURCE_DIR}/../include")
target_compile_features(trailer_director PRIVATE c_std_11)
if(NOT APPLE)
    target_link_libraries(trailer_director PRIVATE m)
endif()
set_target_properties(trailer_director PROPERTIES
    PREFIX ""
    OUTPUT_NAME trailer_director)
if(APPLE)
    set_target_properties(trailer_director PROPERTIES SUFFIX ".dylib")
else()
    set_target_properties(trailer_director PROPERTIES SUFFIX ".so")
endif()
