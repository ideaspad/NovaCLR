add_executable(encoding_test encoding_test.cpp
    ../../../src/bcl/net10/encoding/utf8.cpp
    ../../../src/bcl/net10/encoding/utf16.cpp)
novaclr_configure_target(encoding_test)
target_include_directories(encoding_test PRIVATE ../../../src)
add_test(NAME managed_utf8_encoding COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:encoding_test>)
set_tests_properties(managed_utf8_encoding PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")
