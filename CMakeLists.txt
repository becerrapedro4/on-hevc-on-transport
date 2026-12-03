cmake_minimum_required(VERSION 3.20)
project(ON VERSION 0.1 LANGUAGES C CXX)

# ============================================================================
# Core configuration
# ============================================================================
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_EXTENSIONS OFF)

# MinGW's default printf (msvcrt) mishandles variadic double arguments on x64,
# printing 'nan' for the first floating-point value in a call. Use MinGW's own
# ANSI stdio implementation instead so metrics print correctly.
if(WIN32)
    add_compile_definitions(__USE_MINGW_ANSI_STDIO=1)
endif()

# ============================================================================
# Module switches
# ============================================================================
option(ON_CORE "Build the ON transport core" ON)
option(ON_CODEC "Build the ON codec layer and HEVC backends" ON)
option(ON_APPS "Build ON applications" ON)
option(ON_HEVC_STREAM "Build the HEVC-over-ON sender and receiver" ON)
option(ON_AUDIO "Build the audio engine" OFF)
option(ON_SDK "Build the SDK bindings" OFF)
option(ON_INTEGRATIONS "Build professional integrations" OFF)
option(ON_SERVERS "Build discovery/relay servers" OFF)
option(ON_TOOLS "Build developer tools" OFF)
option(ON_TESTS "Build the test suite" OFF)
option(ON_SECURITY "Build the DTLS-SRTP security module (OpenSSL + libsrtp2)" OFF)

find_package(PkgConfig REQUIRED)

# FFmpeg is usually installed in a custom prefix for this project. Pass
# -DFFMPEG_ROOT=/path/to/ffmpeg and -DX265_ROOT=/path/to/x265 if headers and
# libraries are not on the default pkg-config search path.
set(ON_FFMPEG_ROOT "${FFMPEG_ROOT}" CACHE PATH "FFmpeg install prefix")
set(ON_X265_ROOT "${X265_ROOT}" CACHE PATH "x265 install prefix")
if(ON_FFMPEG_ROOT)
    set(ENV{PKG_CONFIG_PATH} "${ON_FFMPEG_ROOT}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
endif()
if(ON_X265_ROOT)
    set(ENV{PKG_CONFIG_PATH} "${ON_X265_ROOT}/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
endif()

if(ON_CORE)
    add_subdirectory(core)
endif()

if(ON_CODEC)
    add_subdirectory(codec)
endif()

# Fase 1C: the security module is configured before apps/ so the suite's sender
# and receiver can link it for their --secure media path.
if(ON_SECURITY AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/security/CMakeLists.txt")
    add_subdirectory(security)
endif()

if(ON_APPS)
    add_subdirectory(apps)
endif()

# Optional modules: only configured when their sources are present.
foreach(module audio sdk integrations servers tools tests)
    string(TOUPPER "${module}" upper)
    if(ON_${upper} AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${module}/CMakeLists.txt")
        add_subdirectory(${module})
    endif()
endforeach()
