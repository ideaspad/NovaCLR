add_executable(method_identity_test method_identity_test.cpp)
novaclr_configure_target(method_identity_test)
target_include_directories(method_identity_test PRIVATE ../../../src)
target_link_libraries(method_identity_test PRIVATE novaclr)
add_test(NAME managed_method_identity COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:method_identity_test>)
set_tests_properties(managed_method_identity PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")
