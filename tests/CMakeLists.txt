# ON Tests Module
# Unit, integration, and benchmark tests for all ON modules

cmake_minimum_required(VERSION 3.20)
set(ON_TESTS ON)

# Find GoogleTest or implement minimal test main
find_package(GTest REQUIRED)

add_executable(run_tests
    tests/core_test.cpp
    tests/codec_test.cpp
    tests/sdk_test.cpp
    tests/integration_test.cpp
    tests/benchmark_test.cpp
)

target_include_directories(run_tests PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include/on>
)

target_link_libraries(run_tests PRIVATE
    on_core
    on_codec
    on_sdk
    GTest::GTest
    GTest::Main
)

# Benchmark configuration
option(RUN_BENCHMARKS "Run performance benchmarks" OFF)
if(RUN_BENCHMARKS)
    target_compile_definitions(run_tests PRIVATE BUILD_BENCHMARKS=1)
endif()

# Install test runner
install(TARGETS run_tests
    ARCHIVE DESTINATION bin
    LIBRARY DESTINATION bin
    RUNTIME DESTINATION bin)