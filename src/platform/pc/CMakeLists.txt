# SPDX-License-Identifier: GPL-3.0-only
#
# PC runner: the recompiler output in generated/recomp/ + PS2Recomp's stock ps2_runtime.
# The submodule is consumed with add_subdirectory and never modified; its own
# ps2EntryRunner target (which expects generated code copied into the submodule) is not built.
#
# Configure through scripts/build-pc.sh.
cmake_minimum_required(VERSION 3.21)

project(PyrrhicPC LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(PYRRHIC_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(PYRRHIC_PS2RECOMP_DIR "${PYRRHIC_ROOT}/tools/PS2Recomp")
set(PYRRHIC_RECOMP_DIR "${PYRRHIC_ROOT}/generated/recomp" CACHE PATH
    "Recompiler output directory (game-derived, never committed)")
set(PYRRHIC_UNITY_BATCH_SIZE 32 CACHE STRING "Generated files per unity translation unit (0 = no unity build)")
option(PYRRHIC_PCH "Precompile the runtime headers for the generated code" ON)

if(NOT EXISTS "${PYRRHIC_RECOMP_DIR}/register_functions.cpp")
    message(FATAL_ERROR
        "No recompiler output in ${PYRRHIC_RECOMP_DIR}. Run scripts/extract-elf.sh, "
        "scripts/ghidra-export.sh and ps2_recomp first (see CLAUDE.md).")
endif()

# Upstream defaults we do not want here; all can be overridden with -D.
set(PS2X_ENABLE_SCCACHE OFF CACHE BOOL "")
set(PS2X_ENABLE_LTO OFF CACHE BOOL "")       # LTO over the generated code needs many GB
set(PS2X_ENABLE_DEBUG_UI OFF CACHE BOOL "")  # avoids fetching imgui/rlImGui

# SSE4.1 is what upstream's top-level build assumes for the 128-bit register macros.
add_compile_options(-msse4.1)

add_subdirectory("${PYRRHIC_PS2RECOMP_DIR}/ps2xIOP" ps2xIOP EXCLUDE_FROM_ALL)
add_subdirectory("${PYRRHIC_PS2RECOMP_DIR}/ps2xRuntime" ps2xRuntime EXCLUDE_FROM_ALL)

file(GLOB PYRRHIC_RECOMP_SOURCES CONFIGURE_DEPENDS "${PYRRHIC_RECOMP_DIR}/*.cpp")
file(GLOB PYRRHIC_GAME_SOURCES CONFIGURE_DEPENDS
    "${PYRRHIC_ROOT}/src/game/*.cpp"
    "${PYRRHIC_ROOT}/src/platform/pc/*.cpp")

# The generated code is its own object library so that editing handwritten sources never
# reshuffles its unity batches (which would recompile all of it).
add_library(pyrrhic_recomp OBJECT ${PYRRHIC_RECOMP_SOURCES})
target_include_directories(pyrrhic_recomp PRIVATE "${PYRRHIC_RECOMP_DIR}")
target_link_libraries(pyrrhic_recomp PRIVATE ps2_runtime)

add_executable(pyrrhic_pc
    "${PYRRHIC_PS2RECOMP_DIR}/ps2xRuntime/src/main.cpp"
    ${PYRRHIC_GAME_SOURCES}
    $<TARGET_OBJECTS:pyrrhic_recomp>
)
target_include_directories(pyrrhic_pc PRIVATE "${PYRRHIC_ROOT}/src")
target_link_libraries(pyrrhic_pc PRIVATE ps2_runtime)
target_link_options(pyrrhic_pc PRIVATE -Wl,-Map=pyrrhic_pc.map)

if(PYRRHIC_UNITY_BATCH_SIZE GREATER 0)
    set_target_properties(pyrrhic_recomp PROPERTIES
        UNITY_BUILD ON
        UNITY_BUILD_BATCH_SIZE "${PYRRHIC_UNITY_BATCH_SIZE}"
    )
endif()

if(PYRRHIC_PCH)
    target_precompile_headers(pyrrhic_recomp PRIVATE
        "${PYRRHIC_PS2RECOMP_DIR}/ps2xRuntime/include/ps2_runtime_macros.h"
        "${PYRRHIC_PS2RECOMP_DIR}/ps2xRuntime/include/ps2_runtime.h"
        "${PYRRHIC_RECOMP_DIR}/ps2_recompiled_functions.h"
        "${PYRRHIC_RECOMP_DIR}/ps2_recompiled_stubs.h"
        "${PYRRHIC_PS2RECOMP_DIR}/ps2xRuntime/include/ps2_syscalls.h"
        "${PYRRHIC_PS2RECOMP_DIR}/ps2xRuntime/include/ps2_stubs.h"
    )
endif()

# The function-table initialiser is one huge constructor that runs once: optimising it only
# costs compile time and memory.
set_source_files_properties("${PYRRHIC_RECOMP_DIR}/register_functions.cpp" PROPERTIES
    SKIP_UNITY_BUILD_INCLUSION ON
    SKIP_PRECOMPILE_HEADERS ON
    COMPILE_OPTIONS "-O0"
)
