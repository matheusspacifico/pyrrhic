# SPDX-License-Identifier: GPL-3.0-only
#
# 3DS build of the M2 logic benchmark (bench/): pyrrhic-bench.3dsx.
# Configure through scripts/build-3ds.sh (devkitPro's 3DS toolchain file).
#
# With recompiler output present the whole recompiled game is linked in and a guest state
# snapshot is embedded as romfs, so the .3dsx is game-derived and stays in build/. Without
# it (-DPYRRHIC_WITH_GAME=OFF) only the synthetic workloads are built.
cmake_minimum_required(VERSION 3.21)

project(PyrrhicBench3DS LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

get_filename_component(PYRRHIC_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(PYRRHIC_PS2RECOMP_DIR "${PYRRHIC_ROOT}/tools/PS2Recomp")
set(PYRRHIC_RECOMP_DIR "${PYRRHIC_ROOT}/generated/recomp-trim" CACHE PATH
    "Recompiler output directory (game-derived, never committed)")
set(PYRRHIC_SNAPSHOT "${PYRRHIC_ROOT}/generated/bench/frame60.pyrsnap" CACHE FILEPATH
    "Guest state snapshot to embed for the frame replay (game-derived)")
set(PYRRHIC_UNITY_BATCH_SIZE 32 CACHE STRING "Generated files per unity translation unit")
set(PYRRHIC_BENCH_FRAMES 40 CACHE STRING "Frames to replay")
set(PYRRHIC_BENCH_INSTRUCTIONS 0 CACHE STRING
    "Guest instructions the PC counting build reports for the same replay (0 = unknown)")
set(PYRRHIC_BENCH_CHECKSUM 0 CACHE STRING "State checksum the PC build reports for the same replay (0 = unknown)")

if(EXISTS "${PYRRHIC_RECOMP_DIR}/register_functions.cpp")
    option(PYRRHIC_WITH_GAME "Link the recompiled game and build the frame replay" ON)
else()
    option(PYRRHIC_WITH_GAME "Link the recompiled game and build the frame replay" OFF)
endif()

# No SSE or NEON on ARM11: the runtime headers include "sse2neon.h" under this define, and
# src/simd answers that name with the scalar implementation (docs/DECISIONS.md #13).
add_compile_definitions(USE_SSE2NEON)
set(PYRRHIC_RUNTIME_INCLUDES
    "${PYRRHIC_ROOT}/src/simd"
    "${PYRRHIC_ROOT}/src"
    "${PYRRHIC_PS2RECOMP_DIR}/ps2xRuntime/include"
    "${PYRRHIC_PS2RECOMP_DIR}/ps2xRuntime/src/lib/Kernel"
    "${PYRRHIC_PS2RECOMP_DIR}/ps2xIOP/include")
add_compile_options(-ffunction-sections -fdata-sections)
add_link_options(-Wl,--gc-sections)

set(PYRRHIC_BENCH_SOURCES
    "${PYRRHIC_ROOT}/src/platform/3ds/bench_main.cpp"
    "${PYRRHIC_ROOT}/src/platform/3ds/clock_3ds.cpp"
    "${PYRRHIC_ROOT}/bench/synthetic.cpp"
    "${PYRRHIC_ROOT}/src/runtime/mini_runtime.cpp"
    "${PYRRHIC_ROOT}/src/runtime/report.cpp"
    "${PYRRHIC_ROOT}/src/runtime/lean_memory.cpp")

if(PYRRHIC_WITH_GAME)
    file(GLOB PYRRHIC_RECOMP_SOURCES CONFIGURE_DEPENDS "${PYRRHIC_RECOMP_DIR}/*.cpp")
    # The recompiler writes the function table as one constructor with 160,000 assignments,
    # which devkitARM cannot optimise in reasonable time. Build it as constant data instead.
    list(FILTER PYRRHIC_RECOMP_SOURCES EXCLUDE REGEX "/register_functions\\.cpp$")
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(PYRRHIC_STATIC_TABLE "${CMAKE_CURRENT_BINARY_DIR}/static_function_table.cpp")
    add_custom_command(
        OUTPUT "${PYRRHIC_STATIC_TABLE}"
        COMMAND Python3::Interpreter "${PYRRHIC_ROOT}/scripts/make-static-table.py"
                "${PYRRHIC_RECOMP_DIR}/register_functions.cpp" "${PYRRHIC_STATIC_TABLE}"
        DEPENDS "${PYRRHIC_RECOMP_DIR}/register_functions.cpp" "${PYRRHIC_ROOT}/scripts/make-static-table.py"
        VERBATIM)

    # Own object library, as on PC: handwritten edits never recompile the generated code.
    add_library(pyrrhic_recomp OBJECT ${PYRRHIC_RECOMP_SOURCES} "${PYRRHIC_STATIC_TABLE}")
    target_include_directories(pyrrhic_recomp PRIVATE "${PYRRHIC_RECOMP_DIR}" ${PYRRHIC_RUNTIME_INCLUDES})
    # Size first (docs/M2-NOTES.md): -Os and the lean memory-access macros.
    target_compile_options(pyrrhic_recomp PRIVATE -Os "SHELL:-include runtime/lean_memory.h")
    set_target_properties(pyrrhic_recomp PROPERTIES
        UNITY_BUILD ON
        UNITY_BUILD_BATCH_SIZE "${PYRRHIC_UNITY_BATCH_SIZE}")
    set_source_files_properties("${PYRRHIC_STATIC_TABLE}" PROPERTIES
        SKIP_UNITY_BUILD_INCLUSION ON
        COMPILE_OPTIONS "-O0")
    list(APPEND PYRRHIC_BENCH_SOURCES
        "${PYRRHIC_ROOT}/bench/replay.cpp"
        "${PYRRHIC_ROOT}/src/game/scus_97399_bench.cpp"
        "${PYRRHIC_ROOT}/src/runtime/snapshot.cpp"
        $<TARGET_OBJECTS:pyrrhic_recomp>)
else()
    list(APPEND PYRRHIC_BENCH_SOURCES "${PYRRHIC_ROOT}/bench/empty_table.cpp")
endif()

add_executable(pyrrhic-bench ${PYRRHIC_BENCH_SOURCES})
target_include_directories(pyrrhic-bench PRIVATE "${PYRRHIC_ROOT}/bench" ${PYRRHIC_RUNTIME_INCLUDES})
target_compile_options(pyrrhic-bench PRIVATE -O2 -Wall -Wdouble-promotion)
target_link_options(pyrrhic-bench PRIVATE -Wl,-Map=pyrrhic-bench.map)
if(PYRRHIC_WITH_GAME)
    target_compile_definitions(pyrrhic-bench PRIVATE
        PYRRHIC_WITH_GAME=1
        PYRRHIC_BENCH_FRAMES=${PYRRHIC_BENCH_FRAMES}u
        PYRRHIC_BENCH_INSTRUCTIONS=${PYRRHIC_BENCH_INSTRUCTIONS}ull
        PYRRHIC_BENCH_CHECKSUM=${PYRRHIC_BENCH_CHECKSUM}ull)
endif()

# Original artwork only (assets-original/README.md). A .3dsx carries the icon; the banner
# needs a .cia, which this project does not build yet.
ctr_generate_smdh(pyrrhic-bench.smdh
    NAME "Pyrrhic bench"
    DESCRIPTION "Logic benchmark (M2)"
    AUTHOR "Pyrrhic contributors"
    ICON "${PYRRHIC_ROOT}/assets-original/icon-48.png")

if(PYRRHIC_WITH_GAME AND EXISTS "${PYRRHIC_SNAPSHOT}")
    # romfs holds exactly one file: the snapshot, under a fixed name.
    set(PYRRHIC_ROMFS_DIR "${CMAKE_CURRENT_BINARY_DIR}/romfs")
    file(MAKE_DIRECTORY "${PYRRHIC_ROMFS_DIR}")
    configure_file("${PYRRHIC_SNAPSHOT}" "${PYRRHIC_ROMFS_DIR}/frame.pyrsnap" COPYONLY)
    ctr_create_3dsx(pyrrhic-bench SMDH pyrrhic-bench.smdh ROMFS "${PYRRHIC_ROMFS_DIR}")
else()
    ctr_create_3dsx(pyrrhic-bench SMDH pyrrhic-bench.smdh)
endif()
