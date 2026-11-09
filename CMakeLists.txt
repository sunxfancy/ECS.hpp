cmake_minimum_required(VERSION 3.20)
project(ECS_hpp)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# zeroerr's TEST_CASE macros place _Pragma() between a function declarator and
# its body. That form is accepted by Clang/MSVC but rejected by GCC, so prefer
# Clang or MSVC when configuring the suite locally.
if(MSVC)
    set(CMAKE_CXX_FLAGS_DEBUG "/Zi /Od")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(CMAKE_CXX_FLAGS_DEBUG "-g -O0")
else()
    set(CMAKE_CXX_FLAGS_DEBUG "-g -O0")
endif()

include_directories(
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/test
)

set(TEST_SOURCES
    ${CMAKE_SOURCE_DIR}/test/table_world.cpp
    ${CMAKE_SOURCE_DIR}/test/defer_commit.cpp
    ${CMAKE_SOURCE_DIR}/test/handles.cpp
    ${CMAKE_SOURCE_DIR}/test/view_systems.cpp
    ${CMAKE_SOURCE_DIR}/test/visualize.cpp
    ${CMAKE_SOURCE_DIR}/test/main.cpp
)

add_executable(ecs_test ${TEST_SOURCES})

enable_testing()
# $<TARGET_FILE:...> resolves Debug/Release output dirs on multi-config
# generators (Visual Studio) so `ctest -C Debug` finds the binary.
add_test(NAME ecs_test COMMAND $<TARGET_FILE:ecs_test>)


# Independent C++17 regression runner; does not depend on zeroerr macro support.
add_executable(ecs_query_lifetime_test test/query_lifetime.cpp)
target_include_directories(ecs_query_lifetime_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
foreach(_case scope alignment reuse creation_failure component_teardown table_lifetime)
    add_test(NAME ecs_query_lifetime.${_case} COMMAND ecs_query_lifetime_test ${_case})
endforeach()

# A shared provider and its caller must observe the same thread-local override.
find_package(Threads REQUIRED)
add_library(ecs_current_owner SHARED test/shared_current_owner.cpp)
target_compile_definitions(ecs_current_owner PUBLIC EVENGINE_MODULE_DLL
    PRIVATE EVENGINE_EXPORTS_FOUNDATION)
add_library(ecs_current_consumer SHARED test/shared_current_consumer.cpp)
target_link_libraries(ecs_current_consumer PUBLIC ecs_current_owner)
add_executable(ecs_shared_current_test test/shared_current_main.cpp)
target_link_libraries(ecs_shared_current_test PRIVATE ecs_current_consumer Threads::Threads)
set_target_properties(ecs_current_owner ecs_current_consumer ecs_shared_current_test
    PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
add_test(NAME ecs_shared_current COMMAND $<TARGET_FILE:ecs_shared_current_test>)

# Presence bookkeeping must allocate before a component becomes live.
add_executable(ecs_component_allocation_test test/component_allocation.cpp)
target_include_directories(ecs_component_allocation_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
foreach(_case get emplace transfer table_lifetime)
    add_test(NAME ecs_component_allocation.${_case} COMMAND ecs_component_allocation_test ${_case})
endforeach()
