cmake_minimum_required(VERSION 3.20)

# ON Core Transport Module
# C++20 implementation of the ON (Over-Network) transport protocol

add_library(on_core STATIC
    transport.cpp
    on_udp.cpp
)

target_include_directories(on_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include/on>
)

target_compile_definitions(on_core PRIVATE
    ON_PROTOCOL_MAJOR=1
    ON_PROTOCOL_MINOR=1
    ON_PROTOCOL_PATCH=0
)

if(WIN32)
    target_compile_definitions(on_core PRIVATE ON_WINDOWS=1)
    target_link_libraries(on_core PUBLIC ws2_32)
else()
    target_compile_definitions(on_core PRIVATE ON_LINUX=1)
    find_package(Threads REQUIRED)
    target_link_libraries(on_core PUBLIC Threads::Threads)
endif()

install(TARGETS on_core
    ARCHIVE DESTINATION lib
    LIBRARY DESTINATION lib)
