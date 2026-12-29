add_executable(collections_test collections_test.cpp
    ../../src/vm/collections/collections.cpp)
novaclr_configure_target(collections_test)
target_include_directories(collections_test PRIVATE ../../src)
target_link_libraries(collections_test PRIVATE novaclr)
add_test(NAME managed_collections COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:collections_test>)
set_tests_properties(managed_collections PROPERTIES TIMEOUT 360
    ENVIRONMENT "Platform=AnyCPU;LIB=")
