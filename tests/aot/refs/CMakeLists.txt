set(tool "${PROJECT_SOURCE_DIR}/tools/aot/refs")
set(fixture "${CMAKE_CURRENT_BINARY_DIR}/fixture")
configure_file(Arrays.cs "${fixture}/Arrays.cs" COPYONLY)
configure_file(../Scalar.csproj "${fixture}/Arrays.csproj" COPYONLY)
set(dll "${fixture}/bin/Release/net10.0/Arrays.dll")
add_custom_command(OUTPUT "${dll}"
    COMMAND "${CMAKE_COMMAND}" -E env --unset=LIB "${DOTNET_EXECUTABLE}"
        build Arrays.csproj -c Release --nologo -p:Platform=AnyCPU -p:NuGetAudit=false
    WORKING_DIRECTORY "${fixture}"
    DEPENDS "${fixture}/Arrays.cs" "${fixture}/Arrays.csproj"
    VERBATIM)

function(refs_target target)
    add_executable(${target} ${ARGN} "${tool}/maps.cpp")
    novaclr_configure_target(${target})
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src" "${tool}")
    target_link_libraries(${target} PRIVATE novaclr)
endfunction()

refs_target(novaclr_refc "${tool}/emit.cpp")
set(generated "${CMAKE_CURRENT_BINARY_DIR}/arrays.cpp")
add_custom_command(OUTPUT "${generated}"
    COMMAND novaclr_refc "${dll}" "${corelib}" "${generated}" Arrays Select "i32(i32,i32,i32)"
    DEPENDS novaclr_refc "${dll}" "${corelib}" VERBATIM)
refs_target(aot_refs_test refs_test.cpp "${tool}/frame.cpp" "${generated}")
add_test(NAME aot_refs_test COMMAND aot_refs_test "${dll}" "${corelib}")
add_test(NAME aot_refs_reject COMMAND "${CMAKE_COMMAND}"
    "-Drefc=$<TARGET_FILE:novaclr_refc>" "-Ddll=${dll}" "-Dcorelib=${corelib}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/reject.cmake")
set_tests_properties(aot_refs_test aot_refs_reject PROPERTIES TIMEOUT 120)
