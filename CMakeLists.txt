cmake_minimum_required(VERSION 3.22)
project(PatternStudioPDS LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Unified output directories so all DLLs, EXE, and tests reside side by side
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib")

foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/bin")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/bin")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${cfg} "${CMAKE_BINARY_DIR}/lib")
endforeach()

if(MSVC)
    add_compile_options(/utf-8 /EHsc /W3 /permissive- /Zc:__cplusplus)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
elseif(APPLE)
    enable_language(OBJCXX)
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Build architectures for macOS" FORCE)
    endif()
    set(CMAKE_MACOSX_RPATH ON)
    set(CMAKE_BUILD_RPATH "${CMAKE_BINARY_DIR}/bin")
    set(CMAKE_INSTALL_RPATH "@executable_path/../Frameworks;@executable_path")
endif()

option(PDS_BUILD_TESTS "Build automated tests and benchmarks" ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Svg Concurrent Test)

enable_testing()

# Phase 1: pure C++20 geometry kernel
add_subdirectory(libs/pds_geo)

# Phase 2 libraries (added when their CMakeLists.txt exist)
foreach(mod pds_history pds_io pds_nesting pds_tools pds_batch pds_guide pds_ui)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/libs/${mod}/CMakeLists.txt")
        add_subdirectory(libs/${mod})
    endif()
endforeach()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app/main/CMakeLists.txt")
    add_subdirectory(app/main)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/app/batch/CMakeLists.txt")
    add_subdirectory(app/batch)
endif()

if(PDS_BUILD_TESTS)
    foreach(t test_geo test_history test_io test_nesting test_tools test_batch test_ui_audit benchmark_score)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/${t}/CMakeLists.txt")
            add_subdirectory(tests/${t})
        endif()
    endforeach()
endif()
