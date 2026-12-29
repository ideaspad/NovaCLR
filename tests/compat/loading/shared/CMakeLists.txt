set(shared_caller "${CMAKE_CURRENT_BINARY_DIR}/caller")
set(shared_oracle "${CMAKE_CURRENT_BINARY_DIR}/oracle")
configure_file(Caller.csproj "${shared_caller}/Caller.csproj" COPYONLY)
configure_file(Caller.cs "${shared_caller}/Caller.cs" COPYONLY)
configure_file(../../assemblies/Oracle.csproj "${shared_oracle}/Oracle.csproj" COPYONLY)
configure_file(Shared.cs "${shared_oracle}/Shared.cs" COPYONLY)

add_test(NAME loading_shared_caller COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" build "${shared_caller}/Caller.csproj" -c Release
    "-p:PeerAssembly=${resources}/fixtures/LoopB.dll" -p:NuGetAudit=false --output "${shared_caller}/out")
set_tests_properties(loading_shared_caller PROPERTIES
    FIXTURES_REQUIRED loading_resources_dll FIXTURES_SETUP shared_caller_dll TIMEOUT 180)

set(shared_inputs "${oracle}/fixtures" "${alternative}/out" "${resources}/fixtures"
    "${shared_caller}/out" "${shared_oracle}/expected.txt")
add_test(NAME loading_shared_oracle COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" run --project "${shared_oracle}/Oracle.csproj"
    -c Release -p:NuGetAudit=false -- ${shared_inputs})
set_tests_properties(loading_shared_oracle PROPERTIES FIXTURES_SETUP loading_shared_results
    FIXTURES_REQUIRED "assembly_dll;loading_dll;loading_resources_dll;shared_caller_dll" TIMEOUT 180)

add_executable(load_context_shared load_context_shared.cpp)
novaclr_configure_target(load_context_shared)
target_include_directories(load_context_shared PRIVATE "${runtime_src}")
target_link_libraries(load_context_shared PRIVATE novaclr Threads::Threads)
add_test(NAME load_context_shared COMMAND load_context_shared ${shared_inputs})
set_tests_properties(load_context_shared PROPERTIES FIXTURES_REQUIRED loading_shared_results TIMEOUT 90)

set(generic_inputs "${CMAKE_CURRENT_BINARY_DIR}/generic")
foreach(input IN ITEMS Directory.Build.props Root/Root.csproj Middle/Middle.csproj Middle/Middle.cs
                       Leaf/Leaf.csproj Leaf/Leaf.cs)
    configure_file("../../linked/${input}" "${generic_inputs}/${input}" COPYONLY)
endforeach()
configure_file(GenericCaller.cs "${generic_inputs}/Root/GenericCaller.cs" COPYONLY)
configure_file(GenericForward.cs "${generic_inputs}/GenericForward.cs" COPYONLY)
configure_file(GenericOracle.cs "${generic_inputs}/Oracle/GenericOracle.cs" COPYONLY)
configure_file(GenericOracle.csproj "${generic_inputs}/Oracle/GenericOracle.csproj" COPYONLY)

function(loading_shared_variant project_name assembly version source dependency)
    configure_file(Variant.csproj.in "${generic_inputs}/${project_name}/${project_name}.csproj" @ONLY)
endfunction()
loading_shared_variant(Higher Middle 1.10.0.0 Middle/Middle Leaf)
loading_shared_variant(Impl MiddleImpl 2.0.0.0 Middle/Middle Leaf)
loading_shared_variant(Facade Middle 0.9.0.0 GenericForward Impl)
loading_shared_variant(Wrong Leaf 1.0.0.0 Leaf/Leaf "")

add_test(NAME loading_shared_generic_oracle COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" run --project "${generic_inputs}/Oracle/GenericOracle.csproj"
    -c Release -p:NuGetAudit=false -p:BuildInParallel=false -- "${generic_inputs}")
set_tests_properties(loading_shared_generic_oracle PROPERTIES FIXTURES_SETUP shared_generics TIMEOUT 360)
add_test(NAME load_context_shared_generics COMMAND load_context_shared --generics "${generic_inputs}")
set_tests_properties(load_context_shared_generics PROPERTIES FIXTURES_REQUIRED shared_generics TIMEOUT 90)
