cmake_minimum_required(VERSION 3.20)

option(BUILD_ON_VIRTUALCAM_DS "Build Windows DirectShow virtual camera filter" OFF)

if(NOT WIN32)
    return()
endif()

if(NOT BUILD_ON_VIRTUALCAM_DS)
    message(STATUS "ON virtualcam: DirectShow filter disabled (BUILD_ON_VIRTUALCAM_DS=OFF)")
    return()
endif()

# Look for DirectShow base classes.
find_path(DSHOW_INCLUDE_DIR streams.h
    HINTS "C:/Program Files/Microsoft SDKs/Windows/v7.1/Samples/multimedia/directshow/baseclasses"
          "C:/Program Files (x86)/Microsoft SDKs/Windows/v7.1/Samples/multimedia/directshow/baseclasses")
find_library(DSHOW_BASECLASS strmbase
    HINTS "C:/Program Files/Microsoft SDKs/Windows/v7.1/Lib"
          "C:/Program Files (x86)/Microsoft SDKs/Windows/v7.1/Lib")
find_library(DSHOW_STRMIIDS strmiids)

if(NOT DSHOW_INCLUDE_DIR OR NOT DSHOW_BASECLASS OR NOT DSHOW_STRMIIDS)
    message(WARNING "DirectShow base classes not found; skipping on_virtualcam_ds")
    return()
endif()

add_library(on_virtualcam_ds SHARED
    virtualcam_ds.cpp
    virtualcam_ds.def
)
target_include_directories(on_virtualcam_ds PRIVATE ${DSHOW_INCLUDE_DIR})
target_link_libraries(on_virtualcam_ds PRIVATE ${DSHOW_BASECLASS} ${DSHOW_STRMIIDS} ole32 oleaut32 uuid)
set_target_properties(on_virtualcam_ds PROPERTIES
    PREFIX "" SUFFIX ".dll"
)