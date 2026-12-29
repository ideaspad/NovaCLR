add_executable(typed_frame_views_test single_roots_test.cpp)
target_include_directories(typed_frame_views_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_frame_views_test PRIVATE novaclr Threads::Threads)
novaclr_configure_target(typed_frame_views_test)
add_dependencies(typed_frame_views_test priority_plain)

set(frame_views_command "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --plain $<TARGET_FILE:priority_plain> --native-test $<TARGET_FILE:typed_frame_views_test>)
add_test(NAME typed_frame_views_test COMMAND ${frame_views_command} --plain-only)
set_tests_properties(typed_frame_views_test PROPERTIES TIMEOUT 360)

# The trace host remains opt-in, as in the priority suite.
add_custom_target(typed_frame_views_audit
    COMMAND ${frame_views_command} --audit $<TARGET_FILE:bcl_audit_host>
    DEPENDS typed_frame_views_test bcl_audit_host
    VERBATIM)

add_executable(typed_static_views_test static_views/view_statics_test.cpp)
target_include_directories(typed_static_views_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_static_views_test PRIVATE novaclr Threads::Threads)
novaclr_configure_target(typed_static_views_test)
add_dependencies(typed_static_views_test priority_plain)
add_test(NAME typed_static_views_test COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/static_views/verify.py"
    --plain $<TARGET_FILE:priority_plain> --native-test $<TARGET_FILE:typed_static_views_test>)
set_tests_properties(typed_static_views_test PROPERTIES TIMEOUT 480)
