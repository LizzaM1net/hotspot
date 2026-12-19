cmake_minimum_required(VERSION 3.16)

project(hotspot VERSION 0.1 LANGUAGES C CXX)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 23)

enable_testing()

add_subdirectory(hproto)
add_subdirectory(chat)
if(NOT ANDROID)
    add_subdirectory(relay)
    add_subdirectory(tests)
endif()
