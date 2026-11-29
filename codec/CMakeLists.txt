cmake_minimum_required(VERSION 3.20)

# ON Codec Module
# Codec abstraction layer with FFmpeg/libx265 HEVC backends

find_package(PkgConfig REQUIRED)

# Static FFmpeg builds often need libswresample and zlib as transitive deps.
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavcodec
    libavutil
    libswscale
    libswresample
)
pkg_check_modules(X265 REQUIRED IMPORTED_TARGET x265)

add_library(on_codec STATIC
    src/hevc_codec.cpp
)

target_include_directories(on_codec PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include/on>
)

target_link_libraries(on_codec
    PUBLIC
        PkgConfig::FFMPEG
        PkgConfig::X265
)

target_compile_definitions(on_codec PRIVATE
    ON_CODEC_MAJOR=0
    ON_CODEC_MINOR=1
    ON_CODEC_PATCH=0
)

# libx265 is a shared library in most builds: embed an rpath so the binaries
# run without setting LD_LIBRARY_PATH.
if(X265_LIBRARY_DIRS)
    set_target_properties(on_codec PROPERTIES
        INTERFACE_LINK_OPTIONS "-Wl,-rpath,${X265_LIBRARY_DIRS}")
endif()

install(TARGETS on_codec
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib)
