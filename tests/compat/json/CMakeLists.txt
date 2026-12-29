add_executable(compat_json json_test.cpp ../../../src/bcl/net10/json/reader.cpp)
novaclr_configure_target(compat_json)
target_include_directories(compat_json PRIVATE ../../../src)
add_test(NAME compat_json COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native "$<TARGET_FILE:compat_json>")
set_tests_properties(compat_json PROPERTIES TIMEOUT 360)
