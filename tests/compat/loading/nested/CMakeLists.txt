set(nested_source "${CMAKE_CURRENT_BINARY_DIR}/incomplete")
set(nested_oracle "${CMAKE_CURRENT_BINARY_DIR}/oracle")
configure_file(../Alternative.csproj "${nested_source}/Alternative.csproj" COPYONLY)
configure_file(Incomplete.cs "${nested_source}/Incomplete.cs" COPYONLY)
configure_file(../../assemblies/Oracle.csproj "${nested_oracle}/Oracle.csproj" COPYONLY)
configure_file(Oracle.cs "${nested_oracle}/Oracle.cs" COPYONLY)

add_test(NAME loading_nested_inputs COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" build "${nested_source}/Alternative.csproj" -c Release
    -p:NuGetAudit=false --output "${nested_source}/out")
set_tests_properties(loading_nested_inputs PROPERTIES FIXTURES_SETUP nested_impl TIMEOUT 180)
add_test(NAME loading_nested_oracle COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" run --project "${nested_oracle}/Oracle.csproj" -c Release
    -p:NuGetAudit=false -- "${oracle}/fixtures" "${nested_source}/out/Impl.dll")
set_tests_properties(loading_nested_oracle PROPERTIES
    FIXTURES_REQUIRED "assembly_dll;nested_impl" FIXTURES_SETUP nested_forwarders TIMEOUT 180)

add_executable(load_context_nested nested_test.cpp)
novaclr_configure_target(load_context_nested)
target_include_directories(load_context_nested PRIVATE "${runtime_src}")
target_link_libraries(load_context_nested PRIVATE novaclr Threads::Threads)
add_test(NAME load_context_nested COMMAND load_context_nested "${oracle}/fixtures" "${nested_source}/out")
set_tests_properties(load_context_nested PROPERTIES FIXTURES_REQUIRED nested_forwarders TIMEOUT 90)
