add_executable(streams_test streams_test.cpp ../../../src/bcl/net10/streams/memory_stream.cpp)
novaclr_configure_target(streams_test)
target_include_directories(streams_test PRIVATE ../../../src)
add_test(NAME streams_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:streams_test>)
set_tests_properties(streams_differential PROPERTIES TIMEOUT 360)
