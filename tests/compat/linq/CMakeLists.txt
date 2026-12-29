add_executable(compat_linq linq_test.cpp)
novaclr_configure_target(compat_linq)
target_include_directories(compat_linq PRIVATE ../../../src)
target_link_libraries(compat_linq PRIVATE novaclr)
add_test(NAME compat_linq COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native "$<TARGET_FILE:compat_linq>")
set_tests_properties(compat_linq PROPERTIES TIMEOUT 360)
