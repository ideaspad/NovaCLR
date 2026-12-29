add_executable(compat_typedref_exec consumer.c)
novaclr_configure_target(compat_typedref_exec)
target_link_libraries(compat_typedref_exec PRIVATE novaclr)
add_test(NAME compat_typedref_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_typedref_exec>)
set_tests_properties(compat_typedref_exec PROPERTIES TIMEOUT 360)
