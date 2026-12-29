add_executable(member_scopes_test member_scopes_test.cpp)
novaclr_configure_target(member_scopes_test)
target_include_directories(member_scopes_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(member_scopes_test PRIVATE novaclr Threads::Threads)
add_test(NAME load_context_member_scopes COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:member_scopes_test>)
set_tests_properties(load_context_member_scopes PROPERTIES TIMEOUT 360)
