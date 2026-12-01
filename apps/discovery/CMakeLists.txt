# ON Discovery Server: multicast announce/browse for ON sources.
# Listens on 239.255.76.67:6399 (configurable) and keeps a registry of
# announced sources. The ON counterpart of OMT's OMTDiscoveryServer.

add_executable(on_discovery_server main.cpp)

if(WIN32)
    target_link_libraries(on_discovery_server PRIVATE ws2_32)
endif()

if(NOT WIN32 AND NOT APPLE)
    target_link_options(on_discovery_server PRIVATE -s)
endif()

install(TARGETS on_discovery_server RUNTIME DESTINATION bin)
