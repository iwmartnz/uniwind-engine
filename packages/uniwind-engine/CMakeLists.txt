cmake_minimum_required(VERSION 3.22)
project(uniwind_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(UNIWIND_ENABLE_PCH "Enable Precompiled Headers for faster C++ builds" ON)
option(UNIWIND_BUILD_TESTS "Build host C++20 unit tests and benchmarks" OFF)
option(UNIWIND_DIAGNOSTICS "Enable Shadow Tree diagnostics ring buffer" ON)
option(UNIWIND_ANDROID_BUILD "Build as Android NDK shared library for React Native Fabric" OFF)

set(UNIWIND_CORE_SOURCES
    cpp/core/StyleCompiler.cpp
    cpp/shadow/ShadowTreeEngine.cpp
    cpp/bridge/HybridUniwindEngine.cpp
)

if(UNIWIND_ANDROID_BUILD OR ANDROID)
    add_library(uniwind_engine SHARED
        ${UNIWIND_CORE_SOURCES}
        android/src/main/cpp/UniwindJNI.cpp
    )
    target_compile_definitions(uniwind_engine PRIVATE
        REACT_NATIVE_FABRIC=1
        UNIWIND_PLATFORM_ANDROID=1
    )
    find_package(ReactAndroid REQUIRED CONFIG)
    find_package(fbjni REQUIRED CONFIG)
    find_package(NitroModules REQUIRED CONFIG)
    find_library(LOG_LIB log)

    target_link_libraries(uniwind_engine PRIVATE
        ReactAndroid::reactnative
        ReactAndroid::jsi
        fbjni::fbjni
        NitroModules::NitroModules
        ${LOG_LIB}
    )
else()
    add_library(uniwind_engine STATIC ${UNIWIND_CORE_SOURCES})
endif()

target_include_directories(uniwind_engine PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/cpp/pch
)

if(UNIWIND_DIAGNOSTICS)
    target_compile_definitions(uniwind_engine PUBLIC UNIWIND_DIAGNOSTICS=1)
else()
    target_compile_definitions(uniwind_engine PUBLIC UNIWIND_DIAGNOSTICS=0)
endif()

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
    target_compile_options(uniwind_engine PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(uniwind_engine PUBLIC $<$<CONFIG:Release>:-O3 -fno-rtti>)
endif()

# Precompiled Headers (PCH) for fast Android NDK and host builds
if(UNIWIND_ENABLE_PCH)
    target_precompile_headers(uniwind_engine PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/cpp/pch/uniwind_pch.hpp
    )
endif()

if(UNIWIND_BUILD_TESTS)
    enable_testing()

    add_executable(uniwind_engine_tests
        cpp/tests/EngineTests.cpp
    )
    target_link_libraries(uniwind_engine_tests PRIVATE uniwind_engine)
    if(UNIWIND_ENABLE_PCH)
        target_precompile_headers(uniwind_engine_tests REUSE_FROM uniwind_engine)
    endif()
    add_test(NAME UniwindEngineTests COMMAND uniwind_engine_tests)

    add_executable(uniwind_reliability_tests
        cpp/tests/ReliabilityTests.cpp
    )
    target_link_libraries(uniwind_reliability_tests PRIVATE uniwind_engine)
    if(UNIWIND_ENABLE_PCH)
        target_precompile_headers(uniwind_reliability_tests REUSE_FROM uniwind_engine)
    endif()
    add_test(NAME UniwindReliabilityTests COMMAND uniwind_reliability_tests)

    add_executable(uniwind_engine_bench
        cpp/tests/EngineBenchmarks.cpp
    )
    target_link_libraries(uniwind_engine_bench PRIVATE uniwind_engine)
    if(UNIWIND_ENABLE_PCH)
        target_precompile_headers(uniwind_engine_bench REUSE_FROM uniwind_engine)
    endif()
endif()
