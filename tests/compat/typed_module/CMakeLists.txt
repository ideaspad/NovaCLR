# CTest automatically includes this setup when selecting a single dependent test.
set(typed_fixture "${CMAKE_CURRENT_BINARY_DIR}/fixture/$<CONFIG>/CSharp14.dll")
add_test(NAME typed_csharp14_fixture COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/fixture.py" "${typed_fixture}")
set_tests_properties(typed_csharp14_fixture PROPERTIES FIXTURES_SETUP typed_csharp14 TIMEOUT 300)

function(add_typed_check part source)
    set(target "compat_typed_${part}")
    add_executable(${target} "../typed_${part}/${source}")
    novaclr_configure_target(${target})
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(${target} PRIVATE novaclr)
    add_test(NAME ${target} COMMAND ${target} "${typed_fixture}")
    set_tests_properties(${target} PROPERTIES FIXTURES_REQUIRED typed_csharp14 TIMEOUT 90)
endfunction()

add_typed_check(module module_test.cpp)
add_typed_check(verify verify_test.cpp)
add_typed_check(decode decode_test.cpp)
add_typed_check(signatures check.cpp)

function(add_typed_reference part project source)
    set(target "compat_typed_${part}")
    set(base "${CMAKE_CURRENT_BINARY_DIR}/fixture/$<CONFIG>/${project}")
    add_test(NAME typed_${part}_fixture COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/fixture.py" "${base}.dll" --${part})
    set_tests_properties(typed_${part}_fixture PROPERTIES FIXTURES_SETUP typed_${part} TIMEOUT 330)
    add_executable(${target} "${source}")
    novaclr_configure_target(${target})
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(${target} PRIVATE novaclr)
    add_test(NAME ${target} COMMAND ${target} "${base}.dll" "${base}.txt")
    set_tests_properties(${target} PROPERTIES FIXTURES_REQUIRED typed_${part} TIMEOUT 90)
endfunction()

add_typed_reference(interfaces Interfaces interfaces_test.cpp)
add_typed_reference(shapes Shapes ../typed_signatures/shapes_test.cpp)

add_executable(compat_typed_routes ../typed_signatures/routes_test.cpp)
novaclr_configure_target(compat_typed_routes)
target_link_libraries(compat_typed_routes PRIVATE novaclr)
add_test(NAME compat_typed_routes COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/../typed_signatures/routes.py"
    "$<TARGET_FILE:compat_typed_routes>" "${CMAKE_CURRENT_BINARY_DIR}/fixture/$<CONFIG>/Shapes.dll")
set_tests_properties(compat_typed_routes PROPERTIES FIXTURES_REQUIRED typed_shapes TIMEOUT 100)
