cmake_minimum_required(VERSION 3.22)
project(onopus C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Only the static Opus codec library is needed; tests and programs are skipped.
set(OPUS_BUILD_SHARED_LIBRARY OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(OPUS_BUILD_PROGRAMS OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
set(OPUS_INSTALL_CMAKE_CONFIG_MODULE OFF CACHE BOOL "" FORCE)

add_subdirectory(opus EXCLUDE_FROM_ALL)

# Opus is performance-critical; keep it optimized even in Debug builds (the
# NDK default for Debug is -O0, which makes the codec very slow).
target_compile_options(opus PRIVATE $<$<CONFIG:Debug>:-O2>)

add_library(onopus SHARED opus_jni.cpp)
target_link_libraries(onopus PRIVATE opus)

# The vendored Opus build defines OPUS_BUILD itself; make sure the JNI wrapper
# sees the same headers/configuration.
target_compile_definitions(onopus PRIVATE OPUS_BUILD)
