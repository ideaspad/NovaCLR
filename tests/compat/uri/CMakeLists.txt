add_executable(compat_uri uri_test.cpp "${PROJECT_SOURCE_DIR}/src/bcl/net10/uri/uri.cpp")
novaclr_configure_target(compat_uri)
target_include_directories(compat_uri PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME compat_uri COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_uri>)
set_tests_properties(compat_uri PROPERTIES TIMEOUT 300)
