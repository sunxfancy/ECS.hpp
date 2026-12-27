cmake_minimum_required(VERSION 3.20)
project(ecs_consumer LANGUAGES CXX)

# The library target must propagate its C++17 requirement to this consumer.
set(CMAKE_CXX_STANDARD 11)
add_subdirectory(../.. ecs)

if(ECS_BUILD_TESTS OR TARGET ecs_test OR TARGET ecs_query_lifetime_test OR TARGET ecs_shared_current_test)
    message(FATAL_ERROR "ECS.hpp enabled its own tests in a downstream build")
endif()

add_executable(ecs_consumer main.cpp)
target_link_libraries(ecs_consumer PRIVATE ecs::ecs)
enable_testing()
add_test(NAME downstream_example COMMAND ecs_consumer)
