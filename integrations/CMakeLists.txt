# ON Integrations Module
# Professional software integrations (OBS, vMix, Resolume, FFmpeg, NDI, SRT)

cmake_minimum_required(VERSION 3.20)
set(ON_INTEGRATIONS ON)

# Individual integration targets
option(BUILD_FFMPEG_ADAPTER "Build FFmpeg ONC adapter" OFF)
option(BUILD_OBS_PLUGIN "Build OBS Studio plugin" OFF)
option(BUILD_VMIX_INTEGRATION "Build vMix integration" OFF)
option(BUILD_RESOLUME_INTEGRATION "Build Resolume integration" OFF)
option(BUILD_NDI_INTEROP "Build NDI interop adapter" OFF)
option(BUILD_SRT_INTEROP "Build SRT interop adapter" OFF)

if(BUILD_FFMPEG_ADAPTER)
    add_subdirectory(integrations/ffmpeg)
endif()

if(BUILD_OBS_PLUGIN)
    add_subdirectory(integrations/obs)
endif()

if(BUILD_VMIX_INTEGRATION)
    add_subdirectory(integrations/vmix)
endif()

if(BUILD_RESOLUME_INTEGRATION)
    add_subdirectory(integrations/resolume)
endif()

if(BUILD_NDI_INTEROP)
    add_subdirectory(integrations/ndi)
endif()

if(BUILD_SRT_INTEROP)
    add_subdirectory(integrations/srt)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/virtualcam/windows/CMakeLists.txt")
    add_subdirectory(virtualcam/windows)
endif()
if(APPLE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/virtualcam/macos/CMakeLists.txt")
    add_subdirectory(virtualcam/macos)
endif()
