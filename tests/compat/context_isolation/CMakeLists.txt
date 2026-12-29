add_executable(load_context_abi_isolation consumer.c)
novaclr_configure_target(load_context_abi_isolation)
target_link_libraries(load_context_abi_isolation PRIVATE novaclr)

add_test(NAME load_context_abi_isolation COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:load_context_abi_isolation>
    --out "${CMAKE_CURRENT_BINARY_DIR}/runs")
# Leave the coordinator enough time to record an individual timeout and
# reap both hosts (six dotnet steps, four barriers and two child exits).
set_tests_properties(load_context_abi_isolation PROPERTIES TIMEOUT 960)
