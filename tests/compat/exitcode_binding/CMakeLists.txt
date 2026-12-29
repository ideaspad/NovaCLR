# Inputs are the win-x64 .NET 10.0.14 implementation files pinned by TASK-054.
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^[Aa][Rr][Mm]")
    add_executable(exitcode_binding_test binding_test.cpp)
    novaclr_configure_target(exitcode_binding_test)
    target_include_directories(exitcode_binding_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(exitcode_binding_test PRIVATE novaclr)
    add_test(NAME loading_exitcode_binding COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --host $<TARGET_FILE:exitcode_binding_test>)
    set_tests_properties(loading_exitcode_binding PROPERTIES TIMEOUT 900)
endif()
