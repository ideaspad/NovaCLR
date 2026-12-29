find_program(COMPAT_AOT_DOTNET dotnet REQUIRED)
get_filename_component(compat_dotnet "${COMPAT_AOT_DOTNET}" REALPATH)
get_filename_component(compat_root "${compat_dotnet}" DIRECTORY)
set(compat_fx "${compat_root}/shared/Microsoft.NETCore.App/10.0.14")
set(work "${CMAKE_CURRENT_BINARY_DIR}/inputs")
set(oracle "${work}/oracle/bin/Release/net10.0")
set(dll "${oracle}/Compatibility.dll")
set(rows "${work}/cases.txt")
set(selected "${work}/selected.txt")
set(generated "${CMAKE_CURRENT_BINARY_DIR}/compatibility.cpp")
configure_file(Compatibility.csproj "${work}/fixture/Compatibility.csproj" COPYONLY)
configure_file(../integer/Integer.cs "${work}/fixture/Integer.cs" COPYONLY)
configure_file(../intrinsics/Probe.cs "${work}/fixture/Probe.cs" COPYONLY)
configure_file(Oracle.csproj "${work}/oracle/Oracle.csproj" COPYONLY)
configure_file(Program.cs "${work}/oracle/Program.cs" COPYONLY)
add_custom_command(OUTPUT "${dll}" "${rows}" "${selected}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB
        "${COMPAT_AOT_DOTNET}" build "${work}/oracle/Oracle.csproj" -c Release
        -p:NuGetAudit=false -p:Platform=AnyCPU --disable-build-servers --nologo -v:q
    COMMAND "${COMPAT_AOT_DOTNET}" exec --fx-version 10.0.14 "${oracle}/Oracle.dll" "${rows}" "${selected}"
    DEPENDS "${work}/fixture/Compatibility.csproj" "${work}/fixture/Integer.cs"
        "${work}/fixture/Probe.cs" "${work}/oracle/Oracle.csproj" "${work}/oracle/Program.cs"
    VERBATIM)
add_custom_command(OUTPUT "${generated}"
    COMMAND "${CMAKE_COMMAND}" "-Dcompiler=$<TARGET_FILE:novaclr_aotc>" "-Ddll=${dll}"
        "-Dgenerated=${generated}" "-Dselected=${selected}" -P "${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake"
    DEPENDS novaclr_aotc "${dll}" "${rows}" "${selected}" "${CMAKE_CURRENT_SOURCE_DIR}/generate.cmake" VERBATIM)
add_executable(compat_aot_test compat_test.cpp "${generated}")
novaclr_configure_target(compat_aot_test)
target_link_libraries(compat_aot_test PRIVATE novaclr_aot_bridge)
add_test(NAME compat_aot_test COMMAND compat_aot_test "${dll}" "${rows}"
    "${compat_fx}/System.Runtime.dll" "${compat_fx}/System.Private.CoreLib.dll")
set_tests_properties(compat_aot_test PROPERTIES TIMEOUT 120)
