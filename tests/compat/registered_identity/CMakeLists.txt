# TASK-054 pins the Windows x64 implementation images by content.
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^[Aa][Rr][Mm]")
    add_executable(registered_identity_test consumer.c)
    novaclr_configure_target(registered_identity_test)
    target_link_libraries(registered_identity_test PRIVATE novaclr)
    add_test(NAME loading_registered_identity COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --host $<TARGET_FILE:registered_identity_test>)
    add_test(NAME loading_registered_streams COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/streams.py" --host $<TARGET_FILE:registered_identity_test>)
    set_tests_properties(loading_registered_identity loading_registered_streams PROPERTIES TIMEOUT 900)
endif()

add_executable(registered_cycles_test cycles.cpp)
novaclr_configure_target(registered_cycles_test)
target_include_directories(registered_cycles_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(registered_cycles_test PRIVATE novaclr Threads::Threads)
add_test(NAME loading_registered_cycles COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/cycles.py" --native $<TARGET_FILE:registered_cycles_test>)
set_tests_properties(loading_registered_cycles PROPERTIES TIMEOUT 900)
