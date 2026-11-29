# ON SDK Module
# Stable C API, C++ wrappers, language bindings (C#, Python, Kotlin/JNI)

cmake_minimum_required(VERSION 3.20)
set(ON_SDK ON)

add_library(on_sdk STATIC
    on_sdk.h
    on_sdk_cpp.hpp
)

target_include_directories(on_sdk PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include/on>
)

target_sources(on_sdk PUBLIC
    # on_sdk.h - C API complete header
    # on_sdk_cpp.hpp - C++ wrapper classes
)

# Version
target_compile_definitions(on_sdk PRIVATE
    ON_SDK_MAJOR=0
    ON_SDK_MINOR=1
    ON_SDK_PATCH=0
    ON_SDK_VERSION="0.1.0"
)

# API compatibility flags
target_compile_definitions(on_sdk PRIVATE
    ON_API_STABLE=1          # C ABI stable across minor versions
    ON_C_API=1               # C API defined
    ON_CPP_API=1             # C++ wrapper defined
    ON_CSHARP_BINDINGS=1     # C# bindings available
    ON_PYTHON_BINDINGS=1     # Python bindings available
    ON_KOTLIN_JNI=1          # Android Kotlin/JNI available
    ON_ERROR_CODE_COUNT=10   # number of ON_Error values
    ON_SESSION_STATE_COUNT=5 # number of ON_SessionState values
    ON_PACKET_TYPE_COUNT=8   # number of packet types
    ON_CODEC_ID_COUNT=5      # number of ON_CodecID values
)

# Documentation target (doxygen)
find_package(Doxygen REQUIRED)
set(DOXYGEN_OUTPUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/docs/api)
doxygen_doxygen()

# Install
install(TARGETS on_sdk
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib
    PUBLIC_HEADER DESTINATION include/on)

# Package SDK (headers + libs + examples)
set(SDK_PACKAGE_INCLUDES
    include/on/on_sdk.h
    include/on/on_sdk_cpp.hpp
)
install(FILES ${SDK_PACKAGE_INCLUDES} DESTINATION share/on_sdk)