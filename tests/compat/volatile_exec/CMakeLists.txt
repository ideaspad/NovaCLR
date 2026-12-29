add_executable(compat_volatile_exec consumer.c)
novaclr_configure_target(compat_volatile_exec)
target_link_libraries(compat_volatile_exec PRIVATE novaclr)
add_test(NAME compat_volatile_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_volatile_exec>)
set_tests_properties(compat_volatile_exec PROPERTIES TIMEOUT 360)
