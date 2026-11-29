# ON Tools Module
# Build tools, test utilities, benchmarks, generators

cmake_minimum_required(VERSION 3.20)
set(ON_TOOLS ON)

# Tool targets
option(BUILD_ENCODER_TESTER "Build ONC encoder test tool" OFF)
option(BUILD_DECODER_TESTER "Build ONC decoder test tool" OFF)
option(BUILD_BENCHMARK_RUNNER "Build benchmark runner" OFF)
option(BUILD_PACKETIZER "Build packetizer/dump tool" OFF)
option(BUILD_CONFIG_GENERATOR "Build config generator from spec" OFF)

if(BUILD_ENCODER_TESTER)
    add_subdirectory(tools/encoder_tester)
endif()

if(BUILD_DECODER_TESTER)
    add_subdirectory(tools/decoder_tester)
endif()

if(BUILD_BENCHMARK_RUNNER)
    add_subdirectory(tools/benchmark_runner)
endif()

if(BUILD_PACKETIZER)
    add_subdirectory(tools/packetizer)
endif()

if(BUILD_CONFIG_GENERATOR)
    add_subdirectory(tools/config_generator)
endif()