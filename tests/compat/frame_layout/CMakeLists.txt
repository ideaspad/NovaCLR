find_program(FRAME_LAYOUT_DOTNET dotnet REQUIRED)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/fixture")
set(dll "${fixture}/bin/Release/net10.0/FrameLayout.dll")
set(rows "${CMAKE_CURRENT_BINARY_DIR}/expected.txt")
configure_file(FrameLayout.cs "${fixture}/FrameLayout.cs" COPYONLY)
configure_file(FrameLayout.csproj "${fixture}/FrameLayout.csproj" COPYONLY)
add_custom_command(OUTPUT "${dll}" "${rows}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB
        "${FRAME_LAYOUT_DOTNET}" build FrameLayout.csproj -c Release --nologo
        -p:Platform=AnyCPU -p:NuGetAudit=false --disable-build-servers -v:q
    COMMAND "${FRAME_LAYOUT_DOTNET}" exec --fx-version 10.0.14 "${dll}" "${rows}"
    WORKING_DIRECTORY "${fixture}"
    DEPENDS "${fixture}/FrameLayout.cs" "${fixture}/FrameLayout.csproj"
    VERBATIM)
add_custom_target(frame_layout_fixture DEPENDS "${dll}" "${rows}")

add_executable(typed_frame_layout_test frame_layout_test.cpp)
add_dependencies(typed_frame_layout_test frame_layout_fixture)
target_include_directories(typed_frame_layout_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_frame_layout_test PRIVATE novaclr Threads::Threads)
if(NOVACLR_AOT_TESTS)
    set(generated "${CMAKE_CURRENT_BINARY_DIR}/frame_aot.cpp")
    add_custom_command(OUTPUT "${generated}"
        COMMAND novaclr_aotc "${dll}" "${generated}" native
        DEPENDS novaclr_aotc "${dll}" VERBATIM)
    target_sources(typed_frame_layout_test PRIVATE "${generated}")
    target_link_libraries(typed_frame_layout_test PRIVATE novaclr_aot_bridge)
    target_compile_definitions(typed_frame_layout_test PRIVATE NOVACLR_TEST_FRAME_AOT)
endif()
novaclr_configure_target(typed_frame_layout_test)
add_test(NAME typed_frame_layout_test COMMAND typed_frame_layout_test "${dll}" "${rows}")
set_tests_properties(typed_frame_layout_test PROPERTIES TIMEOUT 90)
