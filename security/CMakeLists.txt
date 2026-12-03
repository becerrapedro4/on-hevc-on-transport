cmake_minimum_required(VERSION 3.20)

# ON Security module (Fase 1C): DTLS handshake (OpenSSL) + SRTP (libsrtp2).
# No custom cryptography.

find_package(OpenSSL REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SRTP2 REQUIRED IMPORTED_TARGET libsrtp2)

add_library(on_security STATIC src/dtls_srtp.cpp)
target_include_directories(on_security PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(on_security PUBLIC OpenSSL::SSL OpenSSL::Crypto PkgConfig::SRTP2)

if(WIN32)
    target_link_libraries(on_security PUBLIC ws2_32)
endif()

add_executable(on_secure_test secure_test.cpp)
target_link_libraries(on_secure_test PRIVATE on_security)
