foreach(component IN ITEMS Entry Oracle)
    foreach(ext IN ITEMS cs csproj)
        configure_file(${component}.${ext} "${chain_inputs}/nested/${component}/${component}.${ext}" COPYONLY)
    endforeach()
endforeach()
configure_file(Version.csproj "${chain_inputs}/nested/Version/Version.csproj" COPYONLY)

add_test(NAME loading_inherited_generics_nested_oracle COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" run --project "${chain_inputs}/nested/Oracle/Oracle.csproj" -c Release
    -p:NuGetAudit=false -p:BuildInParallel=false -- "${chain_inputs}")
set_tests_properties(loading_inherited_generics_nested_oracle PROPERTIES
    FIXTURES_REQUIRED inherited_generics FIXTURES_SETUP inherited_nested TIMEOUT 360)

add_executable(load_context_inherited_generics_nested nested_test.cpp)
novaclr_configure_target(load_context_inherited_generics_nested)
target_link_libraries(load_context_inherited_generics_nested PRIVATE novaclr Threads::Threads)
add_test(NAME load_context_inherited_generics_nested COMMAND load_context_inherited_generics_nested "${chain_inputs}")
set_tests_properties(load_context_inherited_generics_nested PROPERTIES FIXTURES_REQUIRED inherited_nested TIMEOUT 90)
