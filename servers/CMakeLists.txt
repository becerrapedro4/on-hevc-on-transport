# ON Servers Module
# Discovery, STUN, TURN, ICE, DTLS-SRTP servers

cmake_minimum_required(VERSION 3.20)
set(ON_SERVERS ON)

# Server targets
option(BUILD_DISCOVERY_SERVER "Build mDNS/DNS-SD discovery server" OFF)
option(BUILD_STUN_SERVER "Build STUN server" OFF)
option(BUILD_TURN_SERVER "Build TURN relay server" OFF)
option(BUILD_ICE_SERVER "Build ICE Lite client" OFF)
option(BUILD_DTLS_SRTP_SERVER "Build DTLS-SRTP setup" OFF)

if(BUILD_DISCOVERY_SERVER)
    add_subdirectory(servers/discovery)
endif()

if(BUILD_STUN_SERVER)
    add_subdirectory(servers/stun)
endif()

if(BUILD_TURN_SERVER)
    add_subdirectory(servers/turn)
endif()

if(BUILD_ICE_SERVER)
    add_subdirectory(servers/ice)
endif()

if(BUILD_DTLS_SRTP_SERVER)
    add_subdirectory(servers/dtls)
endif()