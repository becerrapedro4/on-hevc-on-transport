# ON Viewer: play an ON HEVC stream (reuses the verified receiver pipeline).

add_executable(on_viewer ${CMAKE_CURRENT_SOURCE_DIR}/../hevc_stream/receiver.cpp)
target_link_libraries(on_viewer PRIVATE on_app_common)

pkg_check_modules(SDL2 IMPORTED_TARGET sdl2)
if(SDL2_FOUND)
    target_link_libraries(on_viewer PRIVATE PkgConfig::SDL2)
    target_compile_definitions(on_viewer PRIVATE ON_HAVE_SDL2=1)
else()
    find_package(SDL2 CONFIG QUIET)
    if(SDL2_FOUND)
        target_link_libraries(on_viewer PRIVATE SDL2::SDL2)
        target_compile_definitions(on_viewer PRIVATE ON_HAVE_SDL2=1)
    endif()
endif()

if(NOT WIN32 AND NOT APPLE)
    target_link_options(on_viewer PRIVATE -s)
endif()

if(X265_LIBRARY_DIRS)
    target_link_options(on_viewer PRIVATE "-Wl,-rpath,${X265_LIBRARY_DIRS}")
endif()

install(TARGETS on_viewer RUNTIME DESTINATION bin)
