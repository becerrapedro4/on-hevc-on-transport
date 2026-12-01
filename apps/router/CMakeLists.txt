# ON Matrix Router: forwards ON streams from input ports to output destinations.

add_executable(on_router main.cpp)

if(WIN32)
    target_link_libraries(on_router PRIVATE ws2_32)
endif()

if(NOT WIN32 AND NOT APPLE)
    target_link_options(on_router PRIVATE -s)
endif()

install(TARGETS on_router RUNTIME DESTINATION bin)
