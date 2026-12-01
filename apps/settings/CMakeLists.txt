# ON Settings Manager: simple persistent key/value settings store.

add_executable(on_settings main.cpp)

if(NOT WIN32 AND NOT APPLE)
    target_link_options(on_settings PRIVATE -s)
endif()

install(TARGETS on_settings RUNTIME DESTINATION bin)
