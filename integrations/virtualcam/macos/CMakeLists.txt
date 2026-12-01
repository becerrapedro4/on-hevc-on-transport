cmake_minimum_required(VERSION 3.20)

if(NOT APPLE)
    return()
endif()

option(BUILD_ON_VIRTUALCAM_DAL "Build macOS CoreMediaIO DAL plugin" OFF)
if(NOT BUILD_ON_VIRTUALCAM_DAL)
    return()
endif()

add_library(on_virtualcam_dal MODULE dal_plugin.cpp)
target_link_libraries(on_virtualcam_dal PRIVATE "-framework CoreMediaIO" "-framework CoreMedia" "-framework CoreFoundation")
set_target_properties(on_virtualcam_dal PROPERTIES
    BUNDLE TRUE
    BUNDLE_EXTENSION plugin
    PREFIX ""
)