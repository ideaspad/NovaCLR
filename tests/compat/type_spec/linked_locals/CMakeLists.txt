add_test(NAME managed_linked_locals COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:linked_signature_test>)
set_tests_properties(managed_linked_locals PROPERTIES TIMEOUT 360 ENVIRONMENT "Platform=AnyCPU;LIB=")
