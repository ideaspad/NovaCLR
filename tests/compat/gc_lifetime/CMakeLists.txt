add_executable(gc_lifetime_test lifetime_test.cpp)
novaclr_configure_target(gc_lifetime_test)
target_include_directories(gc_lifetime_test PRIVATE ../../../src)
target_link_libraries(gc_lifetime_test PRIVATE novaclr)
add_test(NAME managed_gc_lifetime COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:gc_lifetime_test>)
set_tests_properties(managed_gc_lifetime PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")
add_test(NAME managed_gc_interactions COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify_interactions.py" --native $<TARGET_FILE:gc_lifetime_test>)
set_tests_properties(managed_gc_interactions PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(gc_targets_test handle_targets.cpp)
novaclr_configure_target(gc_targets_test)
target_include_directories(gc_targets_test PRIVATE ../../../src)
target_link_libraries(gc_targets_test PRIVATE novaclr)
add_test(NAME managed_gc_targets COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify_targets.py" --native $<TARGET_FILE:gc_targets_test>)
set_tests_properties(managed_gc_targets PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(gc_primitive_pins_test primitive_pins.cpp)
novaclr_configure_target(gc_primitive_pins_test)
target_include_directories(gc_primitive_pins_test PRIVATE ../../../src)
target_link_libraries(gc_primitive_pins_test PRIVATE novaclr)
add_test(NAME managed_gc_primitive_pins COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify_primitive_pins.py" --native $<TARGET_FILE:gc_primitive_pins_test>)
set_tests_properties(managed_gc_primitive_pins PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(gc_string_pins_test string_pins.cpp)
novaclr_configure_target(gc_string_pins_test)
target_include_directories(gc_string_pins_test PRIVATE ../../../src)
target_link_libraries(gc_string_pins_test PRIVATE novaclr)
add_test(NAME managed_gc_string_pins COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify_string_pins.py" --native $<TARGET_FILE:gc_string_pins_test>)
set_tests_properties(managed_gc_string_pins PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")

add_executable(gc_field_copies_test field_copies.cpp)
novaclr_configure_target(gc_field_copies_test)
target_include_directories(gc_field_copies_test PRIVATE ../../../src)
target_link_libraries(gc_field_copies_test PRIVATE novaclr)
add_test(NAME managed_gc_field_copies COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify_field_copies.py" --native $<TARGET_FILE:gc_field_copies_test>)
set_tests_properties(managed_gc_field_copies PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")
