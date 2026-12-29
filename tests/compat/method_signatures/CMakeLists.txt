add_executable(method_signatures_test method_signatures_test.cpp)
novaclr_configure_target(method_signatures_test)
target_include_directories(method_signatures_test PRIVATE ../../../src)
target_link_libraries(method_signatures_test PRIVATE novaclr Threads::Threads)
add_test(NAME managed_method_signatures_test COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:method_signatures_test>)
set_tests_properties(managed_method_signatures_test PROPERTIES
    TIMEOUT 480 ENVIRONMENT "Platform=AnyCPU;LIB=")
