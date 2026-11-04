cmake_minimum_required(VERSION 3.16)
project(picotility_tests C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Source files from main/
set(PICO_SOURCES
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_vm.c
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_ram.c
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_cart.c
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_png_cart.c
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_graphics.c
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_audio.c
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_input.c
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_lua_api.cpp
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_mem.c
    ${CMAKE_SOURCE_DIR}/../main/Source/fontdata.cpp
)

# z8lua sources (compile as C++)
file(GLOB Z8LUA_SOURCES "${CMAKE_SOURCE_DIR}/../main/z8lua/*.c")
list(FILTER Z8LUA_SOURCES EXCLUDE REGEX "lua\\.c$")
list(FILTER Z8LUA_SOURCES EXCLUDE REGEX "luac\\.c$")
list(FILTER Z8LUA_SOURCES EXCLUDE REGEX "liolib\\.c$")
list(FILTER Z8LUA_SOURCES EXCLUDE REGEX "loslib\\.c$")
list(FILTER Z8LUA_SOURCES EXCLUDE REGEX "loadlib\\.c$")
list(FILTER Z8LUA_SOURCES EXCLUDE REGEX "ltests\\.c$")
list(FILTER Z8LUA_SOURCES EXCLUDE REGEX "lmathlib\\.c$")
list(FILTER Z8LUA_SOURCES EXCLUDE REGEX "ldblib\\.c$")

# Add C++ files
set(Z8LUA_CPP_SOURCES
    ${Z8LUA_SOURCES}
    ${CMAKE_SOURCE_DIR}/../main/z8lua/math_stubs.cpp
)

# Add executable
add_executable(test_runner
    test_runner.cpp
    ${PICO_SOURCES}
    ${Z8LUA_CPP_SOURCES}
)

target_include_directories(test_runner PRIVATE
    ${CMAKE_SOURCE_DIR}/../main/Include
    ${CMAKE_SOURCE_DIR}/../main/z8lua
)

# Force z8lua C files to compile as C++
set_source_files_properties(${Z8LUA_SOURCES} PROPERTIES LANGUAGE CXX)

target_compile_options(test_runner PRIVATE
    -Wno-write-strings
    -DLUA_USE_LONGJMP
)

# PNG comparison test
add_executable(test_png
    test_png.cpp
    ${PICO_SOURCES}
    ${Z8LUA_CPP_SOURCES}
)

target_include_directories(test_png PRIVATE
    ${CMAKE_SOURCE_DIR}/../main/Include
    ${CMAKE_SOURCE_DIR}/../main/z8lua
)

set_source_files_properties(${Z8LUA_SOURCES} PROPERTIES LANGUAGE CXX)

target_compile_options(test_png PRIVATE
    -Wno-write-strings
    -DLUA_USE_LONGJMP
)

# Input layer unit tests (no I/O, no Lua runtime needed)
add_executable(test_pico_input
    unit/test_pico_input.cpp
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_input.c
)

target_include_directories(test_pico_input PRIVATE
    ${CMAKE_SOURCE_DIR}/../main/Include
)

add_executable(test_pico_mem
    unit/test_pico_mem.cpp
    ${CMAKE_SOURCE_DIR}/../main/Source/pico_mem.c
)

target_include_directories(test_pico_mem PRIVATE
    ${CMAKE_SOURCE_DIR}/../main/Include
)

# Footprint of the Lua state of a cart
add_executable(test_lua_memory
    test_lua_memory.cpp
    ${PICO_SOURCES}
    ${Z8LUA_CPP_SOURCES}
)

target_include_directories(test_lua_memory PRIVATE
    ${CMAKE_SOURCE_DIR}/../main/Include
    ${CMAKE_SOURCE_DIR}/../main/z8lua
)

target_compile_options(test_lua_memory PRIVATE
    -Wno-write-strings
    -DLUA_USE_LONGJMP
)

enable_testing()
add_test(NAME pico_input COMMAND test_pico_input)
add_test(NAME pico_mem COMMAND test_pico_mem)
add_test(NAME lua_memory COMMAND test_lua_memory)
