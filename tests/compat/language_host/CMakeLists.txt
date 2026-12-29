option(NOVACLR_CSHARP14_STRICT "Require correct execution of every C# 14 fixture entry" ON)

add_executable(language_host host.c)
novaclr_configure_target(language_host)
target_link_libraries(language_host PRIVATE novaclr)

set(strict_arg)
if(NOVACLR_CSHARP14_STRICT)
    set(strict_arg --strict)
endif()
add_test(NAME csharp14_host COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" "$<TARGET_FILE:language_host>"
    "${CMAKE_CURRENT_BINARY_DIR}/runs" --new-run ${strict_arg})
set_tests_properties(csharp14_host PROPERTIES TIMEOUT 600)
add_test(NAME csharp14_matrix_checks COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/test_matrix.py")
set_tests_properties(csharp14_matrix_checks PROPERTIES TIMEOUT 30)
