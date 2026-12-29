find_program(FLOATING_DOTNET dotnet REQUIRED)
set(oracle "${CMAKE_CURRENT_BINARY_DIR}/oracle")
set(cases "${CMAKE_CURRENT_BINARY_DIR}/cases.txt")
configure_file(Oracle.csproj "${oracle}/Oracle.csproj" COPYONLY)
configure_file(Program.cs "${oracle}/Program.cs" COPYONLY)
add_custom_command(OUTPUT "${cases}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB
        "${FLOATING_DOTNET}" build "${oracle}/Oracle.csproj" -c Release
        -p:NuGetAudit=false -p:Platform=AnyCPU --disable-build-servers --nologo -v:q
    COMMAND "${FLOATING_DOTNET}" "${oracle}/bin/Release/net10.0/Oracle.dll" "${cases}"
    DEPENDS "${oracle}/Oracle.csproj" "${oracle}/Program.cs"
    VERBATIM)

add_executable(compat_floating float_test.cpp "${cases}")
novaclr_configure_target(compat_floating)
target_include_directories(compat_floating PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME compat_floating COMMAND compat_floating "${cases}")
