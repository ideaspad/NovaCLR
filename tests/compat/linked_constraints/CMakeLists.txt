add_executable(linked_constraints_test linked_constraints_test.cpp)
novaclr_configure_target(linked_constraints_test)
target_include_directories(linked_constraints_test PRIVATE ../../../src)
target_link_libraries(linked_constraints_test PRIVATE novaclr Threads::Threads)
add_test(NAME managed_linked_constraints COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:linked_constraints_test>)
set_tests_properties(managed_linked_constraints PROPERTIES TIMEOUT 600 ENVIRONMENT "Platform=AnyCPU;LIB=")
