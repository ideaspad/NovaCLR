cmake_minimum_required(VERSION 3.20)
set(linked_src "${CMAKE_CURRENT_SOURCE_DIR}/../../../src")
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(NovaLinkedTests LANGUAGES CXX)
    enable_testing()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    find_package(Threads REQUIRED)
    function(novaclr_configure_target target)
        target_compile_features(${target} PRIVATE cxx_std_17)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
            file(GLOB linked_headers CONFIGURE_DEPENDS "${linked_src}/interp/*.h"
                "${linked_src}/metadata/*.h" "${linked_src}/ir/*.h" "${linked_src}/vm/loading/*.h"
                "${linked_src}/vm/loading/*.inc")
            get_target_property(sources ${target} SOURCES)
            set_property(SOURCE ${sources} APPEND PROPERTY OBJECT_DEPENDS "${linked_headers}")
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
        endif()
    endfunction()
    add_library(novaclr STATIC
        "${linked_src}/base/sha256.cpp" "${linked_src}/metadata/pe.cpp"
        "${linked_src}/metadata/tables.cpp" "${linked_src}/metadata/signature.cpp"
        "${linked_src}/metadata/image.cpp" "${linked_src}/metadata/assembly_refs.cpp"
        "${linked_src}/metadata/type_spec.cpp" "${linked_src}/metadata/generic_constraints.cpp"
        "${linked_src}/metadata/linked_generic.cpp"
        "${linked_src}/metadata/method_identity.cpp"
        "${linked_src}/ir/program.cpp" "${linked_src}/interp/execute.cpp"
        "${linked_src}/vm/loading/load_context.cpp")
    target_include_directories(novaclr PRIVATE "${linked_src}")
    novaclr_configure_target(novaclr)
endif()
add_executable(compat_linked linked_test.cpp)
novaclr_configure_target(compat_linked)
target_include_directories(compat_linked PRIVATE "${linked_src}")
target_link_libraries(compat_linked PRIVATE novaclr Threads::Threads)
add_test(NAME compat_linked COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_linked>)
set_tests_properties(compat_linked PROPERTIES TIMEOUT 480)
