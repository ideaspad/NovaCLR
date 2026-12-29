add_executable(generic_constraints_test constraints_test.cpp)
novaclr_configure_target(generic_constraints_test)
target_include_directories(generic_constraints_test PRIVATE ../../../src)
target_link_libraries(generic_constraints_test PRIVATE novaclr)
add_test(NAME managed_generic_constraints COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:generic_constraints_test>)
set_tests_properties(managed_generic_constraints PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")
