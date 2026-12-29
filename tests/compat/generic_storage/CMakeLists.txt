add_executable(compat_generic_storage consumer.cpp)
novaclr_configure_target(compat_generic_storage)
target_include_directories(compat_generic_storage PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_generic_storage PRIVATE novaclr)
add_test(NAME compat_generic_storage COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_generic_storage>)
set_tests_properties(compat_generic_storage PROPERTIES TIMEOUT 360)
