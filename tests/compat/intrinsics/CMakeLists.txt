add_executable(compat_intrinsics consumer.c)
novaclr_configure_target(compat_intrinsics)
target_link_libraries(compat_intrinsics PRIVATE novaclr)
add_test(NAME compat_intrinsics COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_intrinsics>)
set_tests_properties(compat_intrinsics PROPERTIES TIMEOUT 360)
