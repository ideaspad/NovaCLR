cmake_minimum_required(VERSION 3.20)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(NovaTaskTests LANGUAGES CXX)
    enable_testing()
    find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
    find_package(Threads REQUIRED)
    function(novaclr_configure_target target)
        set_target_properties(${target} PROPERTIES
            CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
            if(CMAKE_GENERATOR MATCHES "^Ninja")
                # Localized /showIncludes may omit private headers.
                get_target_property(sources ${target} SOURCES)
                foreach(header IN ITEMS identity task monitor)
                    set_property(SOURCE ${sources} APPEND PROPERTY OBJECT_DEPENDS
                        "${CMAKE_CURRENT_SOURCE_DIR}/../../../src/threading/${header}.h")
                endforeach()
            endif()
        elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
        endif()
    endfunction()
endif()

add_executable(tasks_test tasks_test.cpp ../../../src/threading/task.cpp
    ../../../src/threading/monitor.cpp)
novaclr_configure_target(tasks_test)
target_include_directories(tasks_test PRIVATE ../../../src)
target_link_libraries(tasks_test PRIVATE Threads::Threads)
add_test(NAME tasks_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:tasks_test>)
set_tests_properties(tasks_differential PROPERTIES TIMEOUT 360)
