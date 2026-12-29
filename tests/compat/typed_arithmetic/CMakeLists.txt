find_program(TYPED_ARITHMETIC_DOTNET dotnet REQUIRED)
set(oracle "${CMAKE_CURRENT_BINARY_DIR}/oracle")
set(cases "${CMAKE_CURRENT_BINARY_DIR}/cases.txt")
configure_file(Oracle.csproj "${oracle}/Oracle.csproj" COPYONLY)
configure_file(Program.cs "${oracle}/Program.cs" COPYONLY)
add_custom_command(OUTPUT "${cases}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB
        "${TYPED_ARITHMETIC_DOTNET}" build "${oracle}/Oracle.csproj" -c Release
        -p:NuGetAudit=false -p:Platform=AnyCPU --disable-build-servers --nologo -v:q
    COMMAND "${TYPED_ARITHMETIC_DOTNET}" "${oracle}/bin/Release/net10.0/Oracle.dll" "${cases}"
    DEPENDS "${oracle}/Oracle.csproj" "${oracle}/Program.cs"
    VERBATIM)

add_executable(compat_typed_arithmetic arithmetic_test.cpp "${cases}")
novaclr_configure_target(compat_typed_arithmetic)
target_include_directories(compat_typed_arithmetic PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME compat_typed_arithmetic COMMAND compat_typed_arithmetic "${cases}")
