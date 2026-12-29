add_executable(type_spec_test type_spec_test.cpp)
novaclr_configure_target(type_spec_test)
target_include_directories(type_spec_test PRIVATE ../../../src)
target_link_libraries(type_spec_test PRIVATE novaclr)
add_test(NAME managed_type_spec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:type_spec_test>)
set_tests_properties(managed_type_spec PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(matrix_spec_test matrix/matrix_test.cpp)
novaclr_configure_target(matrix_spec_test)
target_include_directories(matrix_spec_test PRIVATE ../../../src)
target_link_libraries(matrix_spec_test PRIVATE novaclr)
add_test(NAME managed_matrix_type_spec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/matrix/verify.py" --native $<TARGET_FILE:matrix_spec_test>)
set_tests_properties(managed_matrix_type_spec PROPERTIES TIMEOUT 420 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(matrix_cast_test matrix_cast/matrix_cast_test.cpp)
novaclr_configure_target(matrix_cast_test)
target_include_directories(matrix_cast_test PRIVATE ../../../src)
target_link_libraries(matrix_cast_test PRIVATE novaclr)
add_test(NAME managed_matrix_cast COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/matrix_cast/verify.py" --native $<TARGET_FILE:matrix_cast_test>)
set_tests_properties(managed_matrix_cast PROPERTIES TIMEOUT 420 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(instance_of_test instance_of/instance_of_test.cpp)
novaclr_configure_target(instance_of_test)
target_include_directories(instance_of_test PRIVATE ../../../src)
target_link_libraries(instance_of_test PRIVATE novaclr)
add_test(NAME managed_instance_of COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/instance_of/verify.py" --native $<TARGET_FILE:instance_of_test>)
set_tests_properties(managed_instance_of PROPERTIES TIMEOUT 420 ENVIRONMENT "Platform=AnyCPU;LIB=")
