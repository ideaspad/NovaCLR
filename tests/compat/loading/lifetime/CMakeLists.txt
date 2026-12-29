set(lifetime_inputs "${CMAKE_CURRENT_BINARY_DIR}/inputs")
foreach(source IN ITEMS Directory.Build.props Leaf/Leaf.csproj Leaf/Leaf.cs
                        Middle/Middle.csproj Middle/Middle.cs)
    configure_file("../../linked/${source}" "${lifetime_inputs}/${source}" COPYONLY)
endforeach()
configure_file(Probe.csproj "${lifetime_inputs}/Probe/Probe.csproj" COPYONLY)
configure_file(Probe.cs "${lifetime_inputs}/Probe/Probe.cs" COPYONLY)
set(lifetime_output "${lifetime_inputs}/Probe/bin/Release/net10.0")
add_test(NAME loading_lifetime_oracle COMMAND "${CMAKE_COMMAND}" -E env
    --unset=Platform --unset=LIB "${loading_dotnet}" run
    --project "${lifetime_inputs}/Probe/Probe.csproj" -c Release
    -p:NuGetAudit=false -- "${lifetime_output}/initializers.txt")
set_tests_properties(loading_lifetime_oracle PROPERTIES
    FIXTURES_SETUP loading_lifetime_dll TIMEOUT 180)

set(satellite_inputs "${CMAKE_CURRENT_BINARY_DIR}/satellite")
configure_file(../../assemblies/Oracle.csproj "${satellite_inputs}/Satellite.csproj" COPYONLY)
configure_file(Satellite.cs "${satellite_inputs}/Satellite.cs" COPYONLY)
add_test(NAME loading_lifetime_satellite COMMAND "${CMAKE_COMMAND}" -E env
    --unset=Platform --unset=LIB "${loading_dotnet}" run
    --project "${satellite_inputs}/Satellite.csproj" -c Release
    -p:NuGetAudit=false -- "${satellite_inputs}/fr")
set_tests_properties(loading_lifetime_satellite PROPERTIES
    FIXTURES_SETUP loading_lifetime_satellite_dll TIMEOUT 180)

add_executable(load_context_lifetime_test lifetime_test.cpp)
novaclr_configure_target(load_context_lifetime_test)
target_include_directories(load_context_lifetime_test PRIVATE "${runtime_src}")
target_link_libraries(load_context_lifetime_test PRIVATE novaclr Threads::Threads)
add_test(NAME load_context_lifetime_test COMMAND load_context_lifetime_test
    "${resources}/fixtures" "${lifetime_output}" "${satellite_inputs}/fr")
set_tests_properties(load_context_lifetime_test PROPERTIES
    FIXTURES_REQUIRED "loading_resources_dll;loading_lifetime_dll;loading_lifetime_satellite_dll" TIMEOUT 90)
