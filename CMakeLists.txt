
cmake_minimum_required(VERSION 3.20)
project(StatefulTcpStreaming LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(BUILD_TCP_TESTS "Build the unit tests" OFF)
option(BUILD_TCP_DEMOS "Build the unit tests" OFF)

# Main library
add_subdirectory(src)

# Tests
if(BUILD_TCP_TESTS)
    add_subdirectory(tests)
endif()

# Demos
if(BUILD_TCP_DEMOS)
    add_subdirectory(demo)
endif()