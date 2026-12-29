find_program(REF_STRUCT_EXEC_DOTNET dotnet REQUIRED)
set(work "${CMAKE_CURRENT_BINARY_DIR}/inputs")
set(bin "${work}/oracle/bin/Release/net10.0")
set(rows "${work}/cases.txt")
configure_file(RefStruct.csproj "${work}/fixture/RefStruct.csproj" COPYONLY)
configure_file(RefStruct.cs "${work}/fixture/RefStruct.cs" COPYONLY)
configure_file(Oracle.csproj "${work}/oracle/Oracle.csproj" COPYONLY)
configure_file(Program.cs "${work}/oracle/Program.cs" COPYONLY)
add_custom_command(OUTPUT "${bin}/RefStruct.dll" "${rows}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB
        "${REF_STRUCT_EXEC_DOTNET}" build "${work}/oracle/Oracle.csproj" -c Release -m:1
        -p:NuGetAudit=false -p:Platform=AnyCPU --disable-build-servers --nologo -v:q
    COMMAND "${REF_STRUCT_EXEC_DOTNET}" "${bin}/Oracle.dll" "${rows}"
    DEPENDS "${work}/fixture/RefStruct.csproj" "${work}/fixture/RefStruct.cs"
        "${work}/oracle/Oracle.csproj" "${work}/oracle/Program.cs"
    VERBATIM)
add_executable(compat_ref_struct_alias alias.cpp "${rows}")
novaclr_configure_target(compat_ref_struct_alias)
target_include_directories(compat_ref_struct_alias PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_ref_struct_alias PRIVATE novaclr Threads::Threads)
add_test(NAME compat_ref_struct_alias COMMAND compat_ref_struct_alias "${bin}/RefStruct.dll")
set_tests_properties(compat_ref_struct_alias PROPERTIES TIMEOUT 60)

add_executable(compat_ref_struct_exec consumer.c)
add_dependencies(compat_ref_struct_exec compat_ref_struct_alias)
novaclr_configure_target(compat_ref_struct_exec)
target_link_libraries(compat_ref_struct_exec PRIVATE novaclr)
add_test(NAME compat_ref_struct_exec COMMAND compat_ref_struct_exec "${bin}/RefStruct.dll" "${rows}")
set_tests_properties(compat_ref_struct_exec PROPERTIES TIMEOUT 240)
