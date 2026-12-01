# ON Signal Generator: test patterns (static or with motion) over ON.
# The ON counterpart of SIENNA's Signal Generator: feed a receiver, a monitor
# or a router with a known, reproducible source.

add_executable(on_signalgen main.cpp)
target_link_libraries(on_signalgen PRIVATE on_app_common)

if(NOT WIN32 AND NOT APPLE)
    target_link_options(on_signalgen PRIVATE -s)
endif()

if(X265_LIBRARY_DIRS)
    target_link_options(on_signalgen PRIVATE "-Wl,-rpath,${X265_LIBRARY_DIRS}")
endif()

install(TARGETS on_signalgen RUNTIME DESTINATION bin)
