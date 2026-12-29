set(forwarded_oracle "${CMAKE_CURRENT_BINARY_DIR}/oracle")
set(forwarded_images "${CMAKE_CURRENT_BINARY_DIR}/images")
configure_file(Forwarding.csproj "${forwarded_oracle}/Forwarding.csproj" COPYONLY)
configure_file(Oracle.cs "${forwarded_oracle}/Oracle.cs" COPYONLY)
get_filename_component(forwarded_dotnet "${loading_dotnet}" REALPATH)
get_filename_component(forwarded_root "${forwarded_dotnet}" DIRECTORY)
set(forwarded_ref "${forwarded_root}/packs/Microsoft.NETCore.App.Ref/10.0.14/ref/net10.0/System.Runtime.dll")

add_test(NAME loading_forwarded_members_oracle
    COMMAND "${CMAKE_COMMAND}" -E env --unset=Platform --unset=LIB
        "${loading_dotnet}" run --project "${forwarded_oracle}/Forwarding.csproj" -c Release
        -p:NuGetAudit=false -- "${forwarded_images}" "${forwarded_ref}")
set_tests_properties(loading_forwarded_members_oracle PROPERTIES
    FIXTURES_SETUP forwarded_member_images TIMEOUT 240)

add_executable(load_context_forwarded_members forwarded_test.cpp)
novaclr_configure_target(load_context_forwarded_members)
target_include_directories(load_context_forwarded_members PRIVATE "${runtime_src}")
target_link_libraries(load_context_forwarded_members PRIVATE novaclr Threads::Threads)
if(NOT PROJECT_NAME STREQUAL "NovaCLR")
    target_compile_definitions(load_context_forwarded_members PRIVATE NOVACLR_CONTEXT_ONLY)
endif()
add_test(NAME load_context_forwarded_members COMMAND load_context_forwarded_members "${forwarded_images}")
set_tests_properties(load_context_forwarded_members PROPERTIES
    FIXTURES_REQUIRED forwarded_member_images TIMEOUT 90)
