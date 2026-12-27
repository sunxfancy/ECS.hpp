set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(ecs_test
    main.cpp
    table_world.cpp
    defer_commit.cpp
    handles.cpp
    view_systems.cpp
    visualize.cpp
)
target_link_libraries(ecs_test PRIVATE ecs::ecs)
add_test(NAME ecs_test COMMAND ecs_test)

# Independent C++17 regression runner; does not depend on zeroerr macro support.
add_executable(ecs_query_lifetime_test query_lifetime.cpp)
target_link_libraries(ecs_query_lifetime_test PRIVATE ecs::ecs)
foreach(_case scope alignment reuse creation_failure component_teardown table_lifetime)
    add_test(NAME ecs_query_lifetime.${_case} COMMAND ecs_query_lifetime_test ${_case})
endforeach()

# A shared provider and its caller must observe the same thread-local override.
find_package(Threads REQUIRED)
add_library(ecs_current_owner SHARED shared_current_owner.cpp)
target_link_libraries(ecs_current_owner PUBLIC ecs::ecs)
target_compile_definitions(ecs_current_owner PUBLIC EVENGINE_MODULE_DLL
    PRIVATE EVENGINE_EXPORTS_FOUNDATION)
add_library(ecs_current_consumer SHARED shared_current_consumer.cpp)
target_link_libraries(ecs_current_consumer PUBLIC ecs_current_owner)
add_executable(ecs_shared_current_test shared_current_main.cpp)
target_link_libraries(ecs_shared_current_test PRIVATE ecs_current_consumer Threads::Threads)
set_target_properties(ecs_current_owner ecs_current_consumer ecs_shared_current_test
    PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
add_test(NAME ecs_shared_current COMMAND $<TARGET_FILE:ecs_shared_current_test>)

add_executable(ecs_component_allocation_test component_allocation.cpp)
target_link_libraries(ecs_component_allocation_test PRIVATE ecs::ecs)
foreach(_case get emplace transfer table_lifetime)
    add_test(NAME ecs_component_allocation.${_case} COMMAND ecs_component_allocation_test ${_case})
endforeach()
