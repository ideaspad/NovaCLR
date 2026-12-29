add_executable(virtual_delegates consumer.cpp)
novaclr_configure_target(virtual_delegates)
target_link_libraries(virtual_delegates PRIVATE novaclr)
add_test(NAME virtual_delegates COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:virtual_delegates>)
set_tests_properties(virtual_delegates PROPERTIES TIMEOUT 360)
