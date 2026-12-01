cmake_minimum_required(VERSION 3.20)

add_executable(on_virtualcam main.cpp virtual_camera_sink.cpp)
target_link_libraries(on_virtualcam PRIVATE on_app_common)
target_include_directories(on_virtualcam PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# v4l2 is part of the kernel headers (Linux). No extra link needed.
if(NOT WIN32 AND NOT APPLE)
    target_link_options(on_virtualcam PRIVATE -s)
endif()

if(X265_LIBRARY_DIRS)
    target_link_options(on_virtualcam PRIVATE "-Wl,-rpath,${X265_LIBRARY_DIRS}")
endif()

install(TARGETS on_virtualcam RUNTIME DESTINATION bin)
