add_executable(compat_initializer_guards checks.cpp)
novaclr_configure_target(compat_initializer_guards)
target_include_directories(compat_initializer_guards PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_initializer_guards PRIVATE novaclr)
add_test(NAME compat_initializer_guards COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_initializer_guards>)
set_tests_properties(compat_initializer_guards PROPERTIES TIMEOUT 480)
