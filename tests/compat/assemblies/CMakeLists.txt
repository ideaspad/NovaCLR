cmake_minimum_required(VERSION 3.20)
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    project(NovaAssemblyTests LANGUAGES CXX)
    enable_testing()
    set(runtime_src "${CMAKE_CURRENT_SOURCE_DIR}/../../../src")
    add_library(novaclr STATIC
        "${runtime_src}/base/sha256.cpp"
        "${runtime_src}/metadata/pe.cpp"
        "${runtime_src}/metadata/tables.cpp"
        "${runtime_src}/metadata/assembly_refs.cpp")
    target_include_directories(novaclr PRIVATE "${runtime_src}")
    function(novaclr_configure_target target)
        target_compile_features(${target} PRIVATE cxx_std_17)
        if(MSVC)
            target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
        else()
            target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
        endif()
    endfunction()
    novaclr_configure_target(novaclr)
else()
    set(runtime_src "${PROJECT_SOURCE_DIR}/src")
endif()

add_executable(assembly_refs_test assembly_refs_test.cpp)
novaclr_configure_target(assembly_refs_test)
target_include_directories(assembly_refs_test PRIVATE "${runtime_src}")
target_link_libraries(assembly_refs_test PRIVATE novaclr)
find_program(assembly_dotnet dotnet REQUIRED)
set(oracle "${CMAKE_CURRENT_BINARY_DIR}/oracle")
configure_file(Oracle.csproj "${oracle}/Oracle.csproj" COPYONLY)
configure_file(Program.cs "${oracle}/Program.cs" COPYONLY)
add_test(NAME assembly_oracle COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${assembly_dotnet}" run --project "${oracle}/Oracle.csproj"
    -c Release -p:NuGetAudit=false -- "${oracle}/fixtures")
set_tests_properties(assembly_oracle PROPERTIES FIXTURES_SETUP assembly_dll TIMEOUT 180)
add_test(NAME assembly_refs_test COMMAND assembly_refs_test "${oracle}/fixtures")
set_tests_properties(assembly_refs_test PROPERTIES FIXTURES_REQUIRED assembly_dll TIMEOUT 90)
