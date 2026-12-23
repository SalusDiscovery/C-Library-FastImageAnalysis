cmake_minimum_required(VERSION 3.16)
project(FastImageAnalysis VERSION 1.1.11 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Reusable zero-dependency base primitives library (`tools/`)
add_library(fia_tools STATIC
    tools/src/result.cpp
    tools/src/color.cpp
    tools/src/color_calib.cpp
    tools/src/geometry.cpp
    tools/src/edge_snap.cpp
    tools/src/snap_engine.cpp
    tools/src/blob_snap.cpp
    tools/src/filter.cpp
    tools/src/signal.cpp
    tools/src/morphology.cpp
    tools/src/roi.cpp
    tools/src/math.cpp
    tools/src/fft.cpp
    tools/src/background.cpp
    tools/src/tie.cpp
    tools/src/symmetry.cpp
    tools/src/radon.cpp
    tools/src/tube_analysis.cpp
)

target_include_directories(fia_tools PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/include
)

if (MSVC)
    target_compile_options(fia_tools PRIVATE /W4)
else()
    target_compile_options(fia_tools PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Specialized LFA Computer (`computers/lfa/`)
add_library(fia_lfa STATIC
    computers/lfa/src/lfa_computer.cpp
)
target_include_directories(fia_lfa PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/computers/lfa/include
)
target_link_libraries(fia_lfa PUBLIC fia_tools)

# Native developer unit tests (skipped automatically when cross-compiling with Emscripten)
if (NOT EMSCRIPTEN)
    enable_testing()
    add_executable(test_tools tests/tools/test_tools.cpp)
    target_link_libraries(test_tools PRIVATE fia_tools)
    add_test(NAME fia_tools_unit_tests COMMAND test_tools)

    add_executable(test_simulator
        tests/corpus/synthetic_lfa.cpp
        tests/corpus/test_simulator.cpp
    )
    target_include_directories(test_simulator PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/corpus)
    target_link_libraries(test_simulator PRIVATE fia_tools)
    add_test(NAME fia_simulator_tests COMMAND test_simulator)

    add_executable(test_lfa_computer
        tests/corpus/synthetic_lfa.cpp
        tests/computers/test_lfa_computer.cpp
    )
    target_include_directories(test_lfa_computer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/corpus)
    target_link_libraries(test_lfa_computer PRIVATE fia_lfa)
    add_test(NAME fia_lfa_computer_tests COMMAND test_lfa_computer)
endif()
