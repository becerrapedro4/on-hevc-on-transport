# ON Monitor: receive ON streams and report live statistics (no decode).

add_executable(on_monitor main.cpp)
target_link_libraries(on_monitor PRIVATE on_app_common)

if(NOT WIN32 AND NOT APPLE)
    target_link_options(on_monitor PRIVATE -s)
endif()

if(X265_LIBRARY_DIRS)
    target_link_options(on_monitor PRIVATE "-Wl,-rpath,${X265_LIBRARY_DIRS}")
endif()

install(TARGETS on_monitor RUNTIME DESTINATION bin)
