find_program(NUMBER_EXEC_DOTNET dotnet REQUIRED)
set(work "${CMAKE_CURRENT_BINARY_DIR}/inputs")
set(bin "${work}/oracle/bin/Release/net10.0")
set(rows "${work}/cases.txt")
configure_file(Numbers.csproj "${work}/fixture/Numbers.csproj" COPYONLY)
configure_file(Numbers.cs "${work}/fixture/Numbers.cs" COPYONLY)
configure_file(Ledger.cs "${work}/fixture/Ledger.cs" COPYONLY)
configure_file(Oracle.csproj "${work}/oracle/Oracle.csproj" COPYONLY)
configure_file(Program.cs "${work}/oracle/Program.cs" COPYONLY)
add_custom_command(OUTPUT "${bin}/Numbers.dll" "${rows}" "${work}/Finite.dll" "${work}/finite.txt"
        "${work}/Invalid.dll" "${work}/ledger.txt"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB
        "${NUMBER_EXEC_DOTNET}" build "${work}/oracle/Oracle.csproj" -c Release
        -p:NuGetAudit=false -p:Platform=AnyCPU --disable-build-servers --nologo -v:q
    COMMAND "${NUMBER_EXEC_DOTNET}" "${bin}/Oracle.dll" "${rows}" "${work}/Finite.dll"
        "${work}/finite.txt" "${work}/Invalid.dll" "${work}/ledger.txt"
    DEPENDS "${work}/fixture/Numbers.csproj" "${work}/fixture/Numbers.cs" "${work}/fixture/Ledger.cs"
        "${work}/oracle/Oracle.csproj" "${work}/oracle/Program.cs"
    VERBATIM)
add_executable(compat_number_exec consumer.c "${rows}")
novaclr_configure_target(compat_number_exec)
target_link_libraries(compat_number_exec PRIVATE novaclr)
add_test(NAME compat_number_exec COMMAND compat_number_exec "${bin}/Numbers.dll" "${rows}")
add_test(NAME compat_number_exec_finite COMMAND compat_number_exec "${work}/Finite.dll" "${work}/finite.txt" finite)
add_test(NAME compat_number_exec_reject COMMAND compat_number_exec "${work}/Invalid.dll" invalid)
add_test(NAME compat_number_exec_statics COMMAND compat_number_exec "${bin}/Numbers.dll" "${work}/ledger.txt" ledger)
set_tests_properties(compat_number_exec compat_number_exec_finite compat_number_exec_reject PROPERTIES TIMEOUT 240)

add_executable(compat_number_adapter adapter_test.cpp)
novaclr_configure_target(compat_number_adapter)
target_include_directories(compat_number_adapter PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_number_adapter PRIVATE novaclr)
add_test(NAME compat_number_adapter COMMAND compat_number_adapter)
