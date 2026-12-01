cmake_minimum_required(VERSION 3.20)

# HEVC over ON transport: reference sender and receiver.
#
# Both are thin entry points: capture sources, the encode/send pipeline and the
# shared helpers live in apps/common (on_app_common).

add_executable(on_hevc_sender sender.cpp)
target_link_libraries(on_hevc_sender PRIVATE on_app_common)

add_executable(on_hevc_receiver receiver.cpp)
target_link_libraries(on_hevc_receiver PRIVATE on_app_common)

# Video window: SDL2. Optional; without it the receiver runs headless and can
# still save snapshots/recordings. pkg-config is tried first (Linux, MSYS2,
# vcpkg), then the CMake config package (vcpkg/conan/Windows installers).
pkg_check_modules(SDL2 IMPORTED_TARGET sdl2)
if(SDL2_FOUND)
    target_link_libraries(on_hevc_receiver PRIVATE PkgConfig::SDL2)
    target_compile_definitions(on_hevc_receiver PRIVATE ON_HAVE_SDL2=1)
    message(STATUS "HEVC receiver: SDL2 video window enabled (pkg-config)")
else()
    find_package(SDL2 CONFIG QUIET)
    if(SDL2_FOUND)
        target_link_libraries(on_hevc_receiver PRIVATE SDL2::SDL2)
        target_compile_definitions(on_hevc_receiver PRIVATE ON_HAVE_SDL2=1)
        message(STATUS "HEVC receiver: SDL2 video window enabled (CMake config)")
    else()
        message(STATUS "HEVC receiver: headless (SDL2 not found)")
    endif()
endif()

if(NOT WIN32 AND NOT APPLE)
    foreach(target on_hevc_sender on_hevc_receiver)
        target_link_options(${target} PRIVATE -s)
    endforeach()
endif()

# libx265 is often a shared library: keep the rpath on the executables too.
if(X265_LIBRARY_DIRS)
    foreach(target on_hevc_sender on_hevc_receiver)
        target_link_options(${target} PRIVATE "-Wl,-rpath,${X265_LIBRARY_DIRS}")
    endforeach()
endif()

install(TARGETS on_hevc_sender on_hevc_receiver RUNTIME DESTINATION bin)
