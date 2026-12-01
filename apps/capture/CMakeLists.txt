# ON Desktop Capture: screen, window or camera over ON.

add_executable(on_capture main.cpp)
target_link_libraries(on_capture PRIVATE on_app_common)

if(NOT WIN32 AND NOT APPLE)
    target_link_options(on_capture PRIVATE -s)
endif()

if(X265_LIBRARY_DIRS)
    target_link_options(on_capture PRIVATE "-Wl,-rpath,${X265_LIBRARY_DIRS}")
endif()

install(TARGETS on_capture RUNTIME DESTINATION bin)
