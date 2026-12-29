cmake_minimum_required(VERSION 3.20)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(NovaLoadingTests LANGUAGES CXX)
    enable_testing()
    set(runtime_src "${CMAKE_CURRENT_SOURCE_DIR}/../../../src")
    if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_GENERATOR MATCHES "^Ninja")
        # Match the root build's explicit inputs. Localized /showIncludes
        # prefixes can otherwise leave a stale LoadContext object layout.
        file(GLOB loading_headers CONFIGURE_DEPENDS
            "${runtime_src}/base/*.h" "${runtime_src}/bcl/net10/*.h"
            "${runtime_src}/metadata/*.h" "${runtime_src}/ir/*.h"
            "${runtime_src}/interp/*.h" "${runtime_src}/vm/loading/*.h"
            "${runtime_src}/vm/loading/*.inc")
    endif()
    add_library(novaclr STATIC
        "${runtime_src}/base/sha256.cpp"
        "${runtime_src}/metadata/pe.cpp"
        "${runtime_src}/metadata/tables.cpp"
        "${runtime_src}/metadata/signature.cpp"
        "${runtime_src}/metadata/image.cpp"
        "${runtime_src}/metadata/assembly_refs.cpp"
        "${runtime_src}/metadata/type_spec.cpp"
        "${runtime_src}/metadata/generic_constraints.cpp"
        "${runtime_src}/metadata/linked_generic.cpp"
        "${runtime_src}/metadata/method_identity.cpp"
        "${runtime_src}/ir/program.cpp"
        "${runtime_src}/interp/execute.cpp"
        "${runtime_src}/vm/loading/load_context.cpp")
    target_include_directories(novaclr PRIVATE "${runtime_src}")
    function(novaclr_configure_target target)
        target_compile_features(${target} PRIVATE cxx_std_17)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
            if(loading_headers)
                get_target_property(sources ${target} SOURCES)
                set_property(SOURCE ${sources} APPEND PROPERTY OBJECT_DEPENDS "${loading_headers}")
            endif()
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
        endif()
    endfunction()
    novaclr_configure_target(novaclr)
    find_package(Threads REQUIRED)
    find_program(assembly_dotnet dotnet REQUIRED)
    set(oracle "${CMAKE_CURRENT_BINARY_DIR}/oracle")
    configure_file(../assemblies/Oracle.csproj "${oracle}/Oracle.csproj" COPYONLY)
    configure_file(../assemblies/Program.cs "${oracle}/Program.cs" COPYONLY)
    add_test(NAME assembly_oracle COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
        "${assembly_dotnet}" run --project "${oracle}/Oracle.csproj"
        -c Release -p:NuGetAudit=false -- "${oracle}/fixtures")
    set_tests_properties(assembly_oracle PROPERTIES FIXTURES_SETUP assembly_dll TIMEOUT 180)
else()
    set(runtime_src "${PROJECT_SOURCE_DIR}/src")
    set(oracle "${CMAKE_CURRENT_BINARY_DIR}/../assemblies/oracle")
endif()

set(alternative "${CMAKE_CURRENT_BINARY_DIR}/alternative")
configure_file(Alternative.csproj "${alternative}/Alternative.csproj" COPYONLY)
configure_file(Alternative.cs "${alternative}/Alternative.cs" COPYONLY)
find_program(loading_dotnet dotnet REQUIRED)
add_test(NAME loading_alternative COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" build "${alternative}/Alternative.csproj" -c Release
    -p:NuGetAudit=false --output "${alternative}/out")
set_tests_properties(loading_alternative PROPERTIES FIXTURES_SETUP loading_dll TIMEOUT 180)

set(resources "${CMAKE_CURRENT_BINARY_DIR}/resources")
configure_file(../assemblies/Oracle.csproj "${resources}/Oracle.csproj" COPYONLY)
configure_file(Resources.cs "${resources}/Resources.cs" COPYONLY)
add_test(NAME loading_resources COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" run --project "${resources}/Oracle.csproj"
    -c Release -p:NuGetAudit=false -- "${resources}/fixtures")
set_tests_properties(loading_resources PROPERTIES FIXTURES_SETUP loading_resources_dll TIMEOUT 180)

add_executable(load_context_test load_context_test.cpp)
novaclr_configure_target(load_context_test)
target_include_directories(load_context_test PRIVATE "${runtime_src}")
target_link_libraries(load_context_test PRIVATE novaclr Threads::Threads)
add_test(NAME load_context_test COMMAND load_context_test "${oracle}/fixtures"
    "${alternative}/out" "${resources}/fixtures")
set_tests_properties(load_context_test PROPERTIES
    FIXTURES_REQUIRED "assembly_dll;loading_dll;loading_resources_dll" TIMEOUT 90)

add_subdirectory(shared)
add_subdirectory(lifetime)
add_subdirectory(parallel)
add_subdirectory(nested)
add_subdirectory(forwarded_members)
add_subdirectory(inherited)
