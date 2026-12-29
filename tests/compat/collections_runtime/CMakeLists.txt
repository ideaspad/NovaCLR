add_executable(compat_collections_runtime collections_runtime.cpp)
novaclr_configure_target(compat_collections_runtime)
target_include_directories(compat_collections_runtime PRIVATE ../../../src)
target_link_libraries(compat_collections_runtime PRIVATE novaclr)
add_test(NAME compat_collections_runtime COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native "$<TARGET_FILE:compat_collections_runtime>")
set_tests_properties(compat_collections_runtime PROPERTIES TIMEOUT 360)
