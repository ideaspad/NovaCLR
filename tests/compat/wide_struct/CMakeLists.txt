find_program(WIDE_STRUCT_DOTNET dotnet REQUIRED)
set(work "${CMAKE_CURRENT_BINARY_DIR}/inputs")
set(bin "${work}/oracle/bin/Release/net10.0")
set(rows "${work}/cases.txt")
configure_file(WideStruct.csproj "${work}/fixture/WideStruct.csproj" COPYONLY)
configure_file(WideStruct.cs "${work}/fixture/WideStruct.cs" COPYONLY)
configure_file(Oracle.csproj "${work}/oracle/Oracle.csproj" COPYONLY)
configure_file(Program.cs "${work}/oracle/Program.cs" COPYONLY)
add_custom_command(OUTPUT "${bin}/WideStruct.dll" "${rows}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB
        "${WIDE_STRUCT_DOTNET}" build "${work}/oracle/Oracle.csproj" -c Release -m:1
        -p:NuGetAudit=false -p:Platform=AnyCPU --disable-build-servers --nologo -v:q
    COMMAND "${WIDE_STRUCT_DOTNET}" "${bin}/Oracle.dll" "${rows}"
    DEPENDS "${work}/fixture/WideStruct.csproj" "${work}/fixture/WideStruct.cs"
        "${work}/oracle/Oracle.csproj" "${work}/oracle/Program.cs"
    VERBATIM)
add_executable(compat_wide_struct consumer.c "${rows}")
novaclr_configure_target(compat_wide_struct)
target_link_libraries(compat_wide_struct PRIVATE novaclr)
add_test(NAME compat_wide_struct COMMAND compat_wide_struct "${bin}/WideStruct.dll" "${rows}")
set_tests_properties(compat_wide_struct PROPERTIES TIMEOUT 240)
