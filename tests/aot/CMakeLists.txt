find_program(NOVACLR_AOT_DOTNET dotnet REQUIRED)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/fixture")
configure_file(Scalar.cs "${fixture}/Scalar.cs" COPYONLY)
configure_file(Scalar.csproj "${fixture}/Scalar.csproj" COPYONLY)
set(dll "${fixture}/bin/Release/net10.0/Scalar.dll")
add_custom_command(OUTPUT "${dll}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB
        "${NOVACLR_AOT_DOTNET}" build Scalar.csproj -c Release --nologo
        -p:Platform=AnyCPU -p:NuGetAudit=false
    WORKING_DIRECTORY "${fixture}"
    DEPENDS "${fixture}/Scalar.cs" "${fixture}/Scalar.csproj"
    VERBATIM)
set(generated "${CMAKE_CURRENT_BINARY_DIR}/scalar.cpp")
add_custom_command(OUTPUT "${generated}"
    COMMAND novaclr_aotc "${dll}" "${generated}" native
    DEPENDS novaclr_aotc "${dll}" VERBATIM)

add_executable(aot_test bridge_test.cpp "${generated}")
novaclr_configure_target(aot_test)
target_link_libraries(aot_test PRIVATE novaclr_aot_bridge)
if(MSVC)
    target_compile_options(aot_test PRIVATE $<$<CONFIG:Debug>:/Ob0>)
    target_link_options(aot_test PRIVATE /MAP:${CMAKE_CURRENT_BINARY_DIR}/aot.map)
else()
    target_compile_options(aot_test PRIVATE $<$<CONFIG:Debug>:-fno-inline>)
endif()
add_test(NAME aot_test COMMAND aot_test "${dll}")
set_tests_properties(aot_test PROPERTIES TIMEOUT 30)

add_test(NAME aot_bad_token COMMAND "${CMAKE_COMMAND}"
    "-Daotc=$<TARGET_FILE:novaclr_aotc>" "-Ddll=${dll}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/reject.cmake")
set_tests_properties(aot_bad_token PROPERTIES TIMEOUT 30)
add_test(NAME aot_selected COMMAND novaclr_aotc "${dll}" selected.cpp native 06000001)
set_tests_properties(aot_selected PROPERTIES PASS_REGULAR_EXPRESSION "generated 1 verified" TIMEOUT 30)

if(NOVACLR_AOT_METRICS)
    add_subdirectory(metrics)
endif()

if(NOVACLR_AOT_ROOTS)
    add_subdirectory(roots)
endif()
