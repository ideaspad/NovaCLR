add_executable(wide_test wide_test.cpp ../../../src/vm/numerics/wide.cpp)
novaclr_configure_target(wide_test)
target_include_directories(wide_test PRIVATE ../../../src)
add_test(NAME wide_integer_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:wide_test>)
set_tests_properties(wide_integer_differential PROPERTIES TIMEOUT 240)
