add_executable(reflection_test reflection_test.cpp)
novaclr_configure_target(reflection_test)
target_include_directories(reflection_test PRIVATE ../../../src)
target_link_libraries(reflection_test PRIVATE novaclr)
add_test(NAME managed_reflection COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:reflection_test>)
set_tests_properties(managed_reflection PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(reflection_attributes_test attributes_test.cpp)
novaclr_configure_target(reflection_attributes_test)
target_include_directories(reflection_attributes_test PRIVATE ../../../src)
target_link_libraries(reflection_attributes_test PRIVATE novaclr)
add_test(NAME managed_reflection_attributes COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --attributes --native $<TARGET_FILE:reflection_attributes_test>)
set_tests_properties(managed_reflection_attributes PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(reflection_generic_test generic_test.cpp)
novaclr_configure_target(reflection_generic_test)
target_include_directories(reflection_generic_test PRIVATE ../../../src)
target_link_libraries(reflection_generic_test PRIVATE novaclr)
add_test(NAME managed_reflection_generic COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --generic --native $<TARGET_FILE:reflection_generic_test>)
set_tests_properties(managed_reflection_generic PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(reflection_invoke_test invoke_test.cpp)
novaclr_configure_target(reflection_invoke_test)
target_include_directories(reflection_invoke_test PRIVATE ../../../src)
target_link_libraries(reflection_invoke_test PRIVATE novaclr)
add_test(NAME managed_reflection_invoke COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --invoke --native $<TARGET_FILE:reflection_invoke_test>)
set_tests_properties(managed_reflection_invoke PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")
