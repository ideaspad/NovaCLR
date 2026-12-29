set(probe "${CMAKE_CURRENT_BINARY_DIR}/probe")
configure_file(../../assemblies/Oracle.csproj "${probe}/Oracle.csproj" COPYONLY)
configure_file(Probe.cs "${probe}/Probe.cs" COPYONLY)
add_test(NAME loading_parallel_oracle COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" run --project "${probe}/Oracle.csproj" -c Release
    -p:NuGetAudit=false -- "${oracle}/fixtures" "${probe}/fixtures")
set_tests_properties(loading_parallel_oracle PROPERTIES
    FIXTURES_REQUIRED assembly_dll FIXTURES_SETUP loading_parallel_dll TIMEOUT 180)

add_executable(load_context_parallel_test parallel_test.cpp)
novaclr_configure_target(load_context_parallel_test)
target_include_directories(load_context_parallel_test PRIVATE "${runtime_src}")
target_link_libraries(load_context_parallel_test PRIVATE novaclr Threads::Threads)
add_test(NAME load_context_parallel_test COMMAND load_context_parallel_test
    "${oracle}/fixtures" "${probe}/fixtures")
set_tests_properties(load_context_parallel_test PROPERTIES
    FIXTURES_REQUIRED "assembly_dll;loading_parallel_dll" TIMEOUT 90)
