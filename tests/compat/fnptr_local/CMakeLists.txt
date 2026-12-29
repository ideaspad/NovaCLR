add_executable(compat_fnptr_local consumer.c)
novaclr_configure_target(compat_fnptr_local)
target_link_libraries(compat_fnptr_local PRIVATE novaclr)
add_test(NAME compat_fnptr_local COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_fnptr_local>)
set_tests_properties(compat_fnptr_local PROPERTIES TIMEOUT 360)
