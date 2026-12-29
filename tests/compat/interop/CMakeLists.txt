add_executable(interop_test interop_test.cpp ../../../src/vm/interop/imports.cpp)
novaclr_configure_target(interop_test)
target_include_directories(interop_test PRIVATE ../../../src)
target_link_libraries(interop_test PRIVATE novaclr Threads::Threads)
add_test(NAME managed_interop COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:interop_test>)
set_tests_properties(managed_interop PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")
