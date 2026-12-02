# ON Apps Module
# Application suite and reference applications

option(BUILD_ON_STUDIO "Build ON Studio application" OFF)
option(BUILD_ON_MOBILE "Build ON Mobile application" OFF)
option(BUILD_ON_MONITOR "Build ON Monitor application" ON)
option(BUILD_ON_ROUTER "Build ON Router application" ON)
option(BUILD_ON_SETTINGS "Build ON Settings Manager (on_settings)" ON)
option(BUILD_ON_RECORDER "Build ON Recorder application" OFF)
option(BUILD_ON_CONTROL "Build ON Control application" OFF)
option(BUILD_ON_DIAGNOSTICS "Build ON Diagnostics application" OFF)
option(BUILD_ON_CAPTURE "Build ON Desktop Capture (on_capture)" ON)
option(BUILD_ON_VIEWER "Build ON Viewer (on_viewer)" ON)
option(BUILD_ON_SIGNALGEN "Build ON Signal Generator (on_signalgen)" ON)
option(BUILD_ON_DISCOVERY "Build ON Discovery Server (on_discovery_server)" ON)
option(BUILD_ON_VIRTUALCAM "Build ON Virtual Camera feeder (on_virtualcam)" ON)
option(BUILD_ON_SUITE "Build ON Suite desktop shell (on_suite)" ON)

# Shared suite code: capture sources, frame sources and the sender pipeline.
add_subdirectory(common)

if(ON_HEVC_STREAM)
    add_subdirectory(hevc_stream)
endif()

if(BUILD_ON_CAPTURE)
    add_subdirectory(capture)
endif()

if(BUILD_ON_VIEWER AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/viewer/CMakeLists.txt")
    add_subdirectory(viewer)
endif()

if(BUILD_ON_SIGNALGEN)
    add_subdirectory(signalgen)
endif()

if(BUILD_ON_DISCOVERY)
    add_subdirectory(discovery)
endif()

if(BUILD_ON_VIRTUALCAM AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/virtualcam/CMakeLists.txt")
    add_subdirectory(virtualcam)
endif()

if(BUILD_ON_SUITE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/suite/CMakeLists.txt")
    add_subdirectory(suite)
endif()

if(BUILD_ON_STUDIO AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/studio/CMakeLists.txt")
    add_subdirectory(studio)
endif()

if(BUILD_ON_MOBILE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/mobile/CMakeLists.txt")
    add_subdirectory(mobile)
endif()

if(BUILD_ON_MONITOR AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/monitor/CMakeLists.txt")
    add_subdirectory(monitor)
endif()

if(BUILD_ON_ROUTER AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/router/CMakeLists.txt")
    add_subdirectory(router)
endif()

if(BUILD_ON_SETTINGS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/settings/CMakeLists.txt")
    add_subdirectory(settings)
endif()

if(BUILD_ON_RECORDER AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/recorder/CMakeLists.txt")
    add_subdirectory(recorder)
endif()

if(BUILD_ON_CONTROL AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/control/CMakeLists.txt")
    add_subdirectory(control)
endif()

if(BUILD_ON_DIAGNOSTICS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/diagnostics/CMakeLists.txt")
    add_subdirectory(diagnostics)
endif()

# Embed the suite icon into every Windows executable.
if(WIN32)
    set(ON_ICON_RC "${CMAKE_CURRENT_SOURCE_DIR}/../assets/icon.rc")
    foreach(_on_exe
        on_capture
        on_discovery_server
        on_hevc_sender
        on_hevc_receiver
        on_monitor
        on_router
        on_settings
        on_signalgen
        on_suite
        on_viewer
        on_virtualcam
    )
        if(TARGET ${_on_exe})
            target_sources(${_on_exe} PRIVATE ${ON_ICON_RC})
        endif()
    endforeach()
endif()
