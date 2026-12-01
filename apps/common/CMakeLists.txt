# Shared implementation for the ON application suite.
#
# Everything the suite's sender applications have in common lives here: the
# capture sources (screen, window, camera), the frame sources and the
# capture -> HEVC -> ON -> UDP pipeline. Applications stay thin and only own
# their command line.

add_library(on_app_common STATIC
    camera_source.cpp
    capture_source.cpp
    sender_pipeline.cpp
)

target_include_directories(on_app_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(on_app_common PUBLIC on_core on_codec)

# Screen/window/camera capture: FFmpeg libavdevice/libavformat (gdigrab and
# dshow on Windows, x11grab and v4l2 on Linux, avfoundation on macOS).
pkg_check_modules(AVDEVICE IMPORTED_TARGET libavdevice libavformat)
if(AVDEVICE_FOUND)
    target_link_libraries(on_app_common PUBLIC PkgConfig::AVDEVICE)
    target_compile_definitions(on_app_common PUBLIC ON_HAVE_AVDEVICE=1)
    message(STATUS "ON apps: screen/window/camera capture enabled (libavdevice)")
else()
    message(STATUS "ON apps: screen/window/camera capture disabled (libavdevice not found)")
endif()
