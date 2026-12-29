find_program(FRAME_ROOTS_DOTNET dotnet REQUIRED)
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/fixture")
set(dll "${fixture}/bin/Release/net10.0/FrameRoots.dll")
set(rows "${CMAKE_CURRENT_BINARY_DIR}/expected.tsv")
configure_file(FrameRoots.cs "${fixture}/FrameRoots.cs" COPYONLY)
configure_file(FrameRoots.csproj "${fixture}/FrameRoots.csproj" COPYONLY)
add_custom_command(OUTPUT "${dll}" "${rows}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB --unset=PLATFORM
        "${FRAME_ROOTS_DOTNET}" build FrameRoots.csproj -c Release --nologo
        -p:Platform=AnyCPU -p:NuGetAudit=false --disable-build-servers -v:q
    COMMAND "${FRAME_ROOTS_DOTNET}" exec --fx-version 10.0.14 "${dll}" "${rows}"
    WORKING_DIRECTORY "${fixture}"
    DEPENDS "${fixture}/FrameRoots.cs" "${fixture}/FrameRoots.csproj"
    VERBATIM)
add_custom_target(frame_roots_fixture DEPENDS "${dll}" "${rows}")

add_executable(typed_frame_roots_test frame_roots_test.cpp)
add_dependencies(typed_frame_roots_test frame_roots_fixture)
target_include_directories(typed_frame_roots_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_frame_roots_test PRIVATE novaclr Threads::Threads)
novaclr_configure_target(typed_frame_roots_test)
add_test(NAME typed_frame_roots_test COMMAND typed_frame_roots_test "${dll}" "${rows}")
set_tests_properties(typed_frame_roots_test PROPERTIES TIMEOUT 90)
