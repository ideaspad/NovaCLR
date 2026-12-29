add_executable(compat_array_ops consumer.c)
novaclr_configure_target(compat_array_ops)
target_link_libraries(compat_array_ops PRIVATE novaclr)
add_test(NAME compat_array_ops COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_array_ops>)
set_tests_properties(compat_array_ops PROPERTIES TIMEOUT 360)

novaclr_add_test(compat_array_storage storage_test.cpp)
target_include_directories(compat_array_storage PRIVATE "${PROJECT_SOURCE_DIR}/src")

add_executable(compat_int_span int_span_probe.cpp)
novaclr_configure_target(compat_int_span)
target_include_directories(compat_int_span PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_int_span PRIVATE novaclr)
add_test(NAME compat_int_span COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/int_span_compare.py" --native $<TARGET_FILE:compat_int_span>)
set_tests_properties(compat_int_span PROPERTIES TIMEOUT 420)

add_executable(compat_list_span list_span_probe.cpp)
novaclr_configure_target(compat_list_span)
target_include_directories(compat_list_span PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_list_span PRIVATE novaclr)
add_test(NAME compat_list_span COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/list_span_compare.py" --native $<TARGET_FILE:compat_list_span>)
set_tests_properties(compat_list_span PROPERTIES TIMEOUT 480)

if(TARGET priority_plain)
    add_executable(compat_list_span_limits list_span_limits.cpp)
    novaclr_configure_target(compat_list_span_limits)
    target_include_directories(compat_list_span_limits PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(compat_list_span_limits PRIVATE novaclr)
    add_test(NAME compat_public_list_span COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/public_list_span.py" --native $<TARGET_FILE:priority_plain>
        --limits $<TARGET_FILE:compat_list_span_limits>)
    set_tests_properties(compat_public_list_span PROPERTIES TIMEOUT 720)
endif()
