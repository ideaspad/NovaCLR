add_executable(compat_initializer_aliases checks.cpp)
novaclr_configure_target(compat_initializer_aliases)
target_include_directories(compat_initializer_aliases PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_initializer_aliases PRIVATE novaclr)
add_dependencies(compat_generic_static_exec compat_initializer_aliases)
add_test(NAME compat_initializer_aliases COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_initializer_aliases>)
set_tests_properties(compat_initializer_aliases PROPERTIES TIMEOUT 600)
