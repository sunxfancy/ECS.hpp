cmake_minimum_required(VERSION 3.20)
project(ECS_hpp LANGUAGES CXX)

set(ecs_standalone OFF)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(ecs_standalone ON)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

add_library(ecs_hpp INTERFACE)
add_library(ecs::ecs ALIAS ecs_hpp)
target_include_directories(ecs_hpp INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_features(ecs_hpp INTERFACE cxx_std_17)

option(ECS_BUILD_TESTS "Build the ECS.hpp test suite" ${ecs_standalone})
if(ECS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(test)
endif()
