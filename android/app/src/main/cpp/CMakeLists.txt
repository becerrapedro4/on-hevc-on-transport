cmake_minimum_required(VERSION 3.22.1)
project(on_app CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Codec VMX (MIT, de Open Media Transport). En arm64 usa el camino NEON; -DARM64
# es lo que selecciona ese backend (sin él el codec compila y devuelve negro).
add_library(vmx SHARED
        vmx/vmxcodec.cpp
        vmx/vmxcodec_arm.cpp)

target_include_directories(vmx PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/vmx)
target_compile_options(vmx PRIVATE
        -O3
        -fPIC
        -DARM64
        -DANDROID
        -fms-extensions
        -fdeclspec
        -Wno-macro-redefined)

add_library(on_app SHARED on_bridge.cpp)

target_include_directories(on_app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/vmx)
target_compile_options(on_app PRIVATE -fms-extensions -fdeclspec)

find_library(log_lib log)

target_link_libraries(on_app vmx ${log_lib})
