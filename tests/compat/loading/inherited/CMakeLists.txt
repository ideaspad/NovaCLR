set(inherited_inputs "${CMAKE_CURRENT_BINARY_DIR}/inputs")
configure_file(../../linked/Directory.Build.props "${inherited_inputs}/Directory.Build.props" COPYONLY)
foreach(project_name IN ITEMS Caller Contract Outside Target Oracle)
    foreach(ext IN ITEMS cs csproj)
        configure_file("${project_name}.${ext}"
            "${inherited_inputs}/${project_name}/${project_name}.${ext}" COPYONLY)
    endforeach()
endforeach()
foreach(variant IN ITEMS Neighbor Wrong)
    configure_file("${variant}.csproj" "${inherited_inputs}/${variant}/${variant}.csproj" COPYONLY)
endforeach()

add_test(NAME loading_inherited_oracle COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
    "${loading_dotnet}" run --project "${inherited_inputs}/Oracle/Oracle.csproj" -c Release
    -p:NuGetAudit=false -p:BuildInParallel=false -- "${inherited_inputs}")
set_tests_properties(loading_inherited_oracle PROPERTIES FIXTURES_SETUP inherited_results TIMEOUT 360)

add_executable(load_context_inherited inherited_test.cpp)
novaclr_configure_target(load_context_inherited)
target_include_directories(load_context_inherited PRIVATE "${runtime_src}")
target_link_libraries(load_context_inherited PRIVATE novaclr Threads::Threads)
add_test(NAME load_context_inherited COMMAND load_context_inherited "${inherited_inputs}")
add_test(NAME load_context_inherited_foreign COMMAND load_context_inherited "${inherited_inputs}" --foreign)
set_tests_properties(load_context_inherited load_context_inherited_foreign
    PROPERTIES FIXTURES_REQUIRED inherited_results TIMEOUT 90)

# The standalone loading project only builds the internal loader.
if(PROJECT_NAME STREQUAL "NovaCLR")
    target_compile_definitions(load_context_inherited PRIVATE NOVACLR_INHERITED_ABI)
    add_test(NAME load_context_inherited_abi COMMAND load_context_inherited "${inherited_inputs}" --abi)
    add_test(NAME load_context_inherited_foreign_abi COMMAND load_context_inherited "${inherited_inputs}" --foreign --abi)
    set_tests_properties(load_context_inherited_abi load_context_inherited_foreign_abi
        PROPERTIES FIXTURES_REQUIRED inherited_results TIMEOUT 90)
endif()

add_subdirectory(generics)
