if(WIN32)
    add_executable(compat_process process_test.cpp
        "${PROJECT_SOURCE_DIR}/src/bcl/net10/process/process.cpp")
    novaclr_configure_target(compat_process)
    target_include_directories(compat_process PRIVATE "${PROJECT_SOURCE_DIR}/src")
    add_test(NAME compat_process COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_process>)
    set_tests_properties(compat_process PROPERTIES TIMEOUT 360)
endif()
