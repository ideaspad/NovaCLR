add_executable(compat_typed_dispatch dispatch_test.cpp)
novaclr_configure_target(compat_typed_dispatch)
target_include_directories(compat_typed_dispatch PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_typed_dispatch PRIVATE novaclr)
add_test(NAME compat_typed_dispatch COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_typed_dispatch>)
set_tests_properties(compat_typed_dispatch PROPERTIES TIMEOUT 360)
