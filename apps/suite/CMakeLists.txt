cmake_minimum_required(VERSION 3.20)

# ON Suite: the desktop shell. It starts and supervises the suite's tools and
# never shows a console window (WIN32 executable + CREATE_NO_WINDOW children).
pkg_check_modules(ON_SUITE_SDL2 IMPORTED_TARGET sdl2)
pkg_check_modules(ON_SUITE_SDL2TTF IMPORTED_TARGET SDL2_ttf)
if(NOT ON_SUITE_SDL2TTF_FOUND)
    pkg_check_modules(ON_SUITE_SDL2TTF IMPORTED_TARGET sdl2_ttf)
endif()

if(NOT ON_SUITE_SDL2_FOUND OR NOT ON_SUITE_SDL2TTF_FOUND)
    message(WARNING
        "ON Suite needs SDL2 and SDL2_ttf (pkg-config sdl2 / SDL2_ttf); "
        "on_suite is not built")
    return()
endif()

add_executable(on_suite main.cpp)
target_link_libraries(on_suite PRIVATE PkgConfig::ON_SUITE_SDL2
                                        PkgConfig::ON_SUITE_SDL2TTF)
target_include_directories(on_suite PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# No console window: the shell draws its own UI.
if(WIN32)
    set_target_properties(on_suite PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(NOT WIN32 AND NOT APPLE)
    target_link_options(on_suite PRIVATE -s)
endif()

install(TARGETS on_suite RUNTIME DESTINATION bin)
