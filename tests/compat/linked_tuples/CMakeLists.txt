add_executable(linked_tuples_test linked_tuples_test.cpp)
novaclr_configure_target(linked_tuples_test)
target_include_directories(linked_tuples_test PRIVATE ../../../src)
target_link_libraries(linked_tuples_test PRIVATE novaclr Threads::Threads)
add_test(NAME managed_linked_tuples COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:linked_tuples_test>)
set_tests_properties(managed_linked_tuples PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")
