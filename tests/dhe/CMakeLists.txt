option(NOVACLR_DHE_TESTS "Build native scalar DHE experiments" OFF)
if(NOT NOVACLR_DHE_TESTS)
    return()
endif()
if(NOT TARGET novaclr_aotc OR NOT TARGET novaclr_aot_bridge)
    message(FATAL_ERROR "DHE experiments require the native AOT test tools")
endif()

find_program(DHE_DOTNET dotnet REQUIRED)
set(source "${PROJECT_SOURCE_DIR}/docs/examples/DheStudy/Variant")
set(dlls "")
foreach(variant BASE MOVE MULTIPLY REBIND)
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/fixtures/${variant}")
    set(dll "${dir}/bin/Release/net10.0/Rules.dll")
    add_custom_command(OUTPUT "${dll}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${dir}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${source}/Rules.cs" "${source}/Rules.csproj" "${dir}"
        COMMAND "${DHE_DOTNET}" build "${dir}/Rules.csproj" -c Release
            --disable-build-servers -p:NuGetAudit=false -p:Platform=AnyCPU
            "-p:Variant=${variant}" -o "${dir}/bin/Release/net10.0" -v:q
        DEPENDS "${source}/Rules.cs" "${source}/Rules.csproj" VERBATIM)
    list(APPEND dlls "${dll}")
endforeach()
list(GET dlls 0 baseline)
set(generated "${CMAKE_CURRENT_BINARY_DIR}/baseline.cpp")
add_custom_command(OUTPUT "${generated}"
    COMMAND novaclr_aotc "${baseline}" "${generated}" native
    DEPENDS novaclr_aotc "${baseline}" VERBATIM)
add_custom_target(novaclr_dhe_fixtures DEPENDS ${dlls})
add_executable(novaclr_dhe_test routing_test.cpp
    ../../tools/dhe/analyze.cpp ../../src/vm/routing/session.cpp "${generated}")
add_dependencies(novaclr_dhe_test novaclr_dhe_fixtures)
target_link_libraries(novaclr_dhe_test PRIVATE novaclr_aot_bridge)
target_include_directories(novaclr_dhe_test PRIVATE ../../tools)
novaclr_configure_target(novaclr_dhe_test)
if(MSVC)
    target_compile_options(novaclr_dhe_test PRIVATE /permissive-
        $<$<CONFIG:Debug>:/Ob0> $<$<CONFIG:Release>:/GL>)
    target_link_options(novaclr_dhe_test PRIVATE
        $<$<CONFIG:Debug>:/OPT:NOICF> $<$<CONFIG:Release>:/LTCG>)
else()
    target_compile_options(novaclr_dhe_test PRIVATE $<$<CONFIG:Debug>:-fno-inline>)
endif()
add_test(NAME dhe_routing COMMAND novaclr_dhe_test ${dlls})
set_tests_properties(dhe_routing PROPERTIES TIMEOUT 90)

# The execution-owner integration test consumes this same generated package.
include("${PROJECT_SOURCE_DIR}/tests/threading/dhe.cmake")

# V08 inspects the final MSVC x64 image. Other toolchains retain the graph test.
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND CMAKE_BUILD_TYPE STREQUAL "Release")
    include("${CMAKE_CURRENT_SOURCE_DIR}/legacy/legacy.cmake")
endif()
