# The parent target owns generation of scalar.cpp and the matching DLL.
# Build it first so parallel generators never run a second producer.
set_source_files_properties("${generated}" PROPERTIES GENERATED TRUE)
add_executable(aot_roots_test roots_test.cpp "${generated}")
add_dependencies(aot_roots_test aot_test)
novaclr_configure_target(aot_roots_test)
target_link_libraries(aot_roots_test PRIVATE novaclr_aot_bridge)
add_test(NAME aot_roots_test COMMAND aot_roots_test "${dll}")
set_tests_properties(aot_roots_test PROPERTIES TIMEOUT 30)

set(initializer_dir "${CMAKE_CURRENT_BINARY_DIR}/fixture")
configure_file(Initializer.cs "${initializer_dir}/Initializer.cs" COPYONLY)
configure_file(Initializer.csproj "${initializer_dir}/Initializer.csproj" COPYONLY)
set(initializer_dll "${initializer_dir}/bin/Release/net10.0/Initializer.dll")
set(initializer_cpp "${CMAKE_CURRENT_BINARY_DIR}/initializer.cpp")
add_custom_command(OUTPUT "${initializer_dll}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB
        "${NOVACLR_AOT_DOTNET}" build Initializer.csproj -c Release --nologo
        -p:Platform=AnyCPU -p:NuGetAudit=false
    WORKING_DIRECTORY "${initializer_dir}"
    DEPENDS "${initializer_dir}/Initializer.cs" "${initializer_dir}/Initializer.csproj"
    VERBATIM)
add_custom_command(OUTPUT "${initializer_cpp}"
    COMMAND novaclr_aotc "${initializer_dll}" "${initializer_cpp}" native 06000001 06000002
    DEPENDS novaclr_aotc "${initializer_dll}" VERBATIM)
add_executable(aot_initialization_test initialization_test.cpp "${initializer_cpp}"
    ../../../src/vm/initialization/session.cpp)
novaclr_configure_target(aot_initialization_test)
target_link_libraries(aot_initialization_test PRIVATE novaclr_aot_bridge)
add_test(NAME initialization_reference COMMAND "${NOVACLR_AOT_DOTNET}" "${initializer_dll}")
add_test(NAME aot_initialization_test COMMAND aot_initialization_test "${initializer_dll}")
set_tests_properties(initialization_reference aot_initialization_test PROPERTIES TIMEOUT 30)
