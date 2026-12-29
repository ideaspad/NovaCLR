set(variant_args)
if(NOVACLR_CSHARP14_STRICT)
    list(APPEND variant_args --strict)
endif()
add_test(NAME csharp14_variants COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" "$<TARGET_FILE:language_host>"
    "${CMAKE_CURRENT_BINARY_DIR}/runs" --new-run ${variant_args})
set_tests_properties(csharp14_variants PROPERTIES TIMEOUT 600)
add_test(NAME csharp14_variant_checks COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/test_variants.py")
set_tests_properties(csharp14_variant_checks PROPERTIES TIMEOUT 30)
