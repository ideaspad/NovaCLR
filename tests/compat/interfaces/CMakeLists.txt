add_executable(novaclr_interfaces_test interfaces_test.cpp)
novaclr_configure_target(novaclr_interfaces_test)
target_include_directories(novaclr_interfaces_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(novaclr_interfaces_test PRIVATE novaclr)
add_test(NAME typed_interfaces COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:novaclr_interfaces_test>)
set_tests_properties(typed_interfaces PROPERTIES TIMEOUT 360)

add_executable(novaclr_constrained_test constrained_test.c)
novaclr_configure_target(novaclr_constrained_test)
target_link_libraries(novaclr_constrained_test PRIVATE novaclr)
add_test(NAME typed_constrained COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --constrained --native $<TARGET_FILE:novaclr_constrained_test>)
set_tests_properties(typed_constrained PROPERTIES TIMEOUT 360)

add_executable(novaclr_dispatch_timing_test dispatch_timing.cpp)
novaclr_configure_target(novaclr_dispatch_timing_test)
target_link_libraries(novaclr_dispatch_timing_test PRIVATE novaclr)
foreach(suite IN ITEMS dispatch_timing static_method_slots static_defaults)
    add_test(NAME typed_${suite} COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/${suite}.py" --native $<TARGET_FILE:novaclr_dispatch_timing_test>)
    set_tests_properties(typed_${suite} PROPERTIES TIMEOUT 600)
endforeach()

add_test(NAME typed_remote_static COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/remote_static.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(typed_remote_static PROPERTIES TIMEOUT 600)

add_test(NAME typed_core_operators COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/core_operators.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(typed_core_operators PROPERTIES TIMEOUT 600)

foreach(operators IN ITEMS inherited_operators derived_operators generic_implementer generic_value generic_value_array)
    add_test(NAME typed_${operators} COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/${operators}.py" --native $<TARGET_FILE:priority_plain>)
    set_tests_properties(typed_${operators} PROPERTIES TIMEOUT 600)
endforeach()

add_test(NAME typed_closed_interface_defaults COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/closed_defaults/verify.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(typed_closed_interface_defaults PROPERTIES TIMEOUT 480)

add_test(NAME typed_imported_interface_defaults COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/imported_defaults/verify.py" --plain $<TARGET_FILE:priority_plain>)
set_tests_properties(typed_imported_interface_defaults PROPERTIES TIMEOUT 480)

add_test(NAME typed_split_interface_defaults COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/split_defaults/verify.py" --plain $<TARGET_FILE:priority_plain>
    --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(typed_split_interface_defaults PROPERTIES TIMEOUT 480)

add_test(NAME typed_closed_struct_defaults COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/closed_struct_defaults.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(typed_closed_struct_defaults PROPERTIES TIMEOUT 420)

add_test(NAME typed_nested_default_calls COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/nested_default_calls.py"
    --plain $<TARGET_FILE:priority_plain> --audit $<TARGET_FILE:bcl_audit_host>)
set_tests_properties(typed_nested_default_calls PROPERTIES TIMEOUT 480)
