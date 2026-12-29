if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^[Aa][Rr][Mm]")
    add_executable(loading_methodspec_test methodspec_test.cpp)
    novaclr_configure_target(loading_methodspec_test)
    target_include_directories(loading_methodspec_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(loading_methodspec_test PRIVATE novaclr)
    add_test(NAME loading_methodspec COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --host $<TARGET_FILE:loading_methodspec_test>)
    set_tests_properties(loading_methodspec PROPERTIES TIMEOUT 900)
endif()
