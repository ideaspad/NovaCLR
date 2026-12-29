add_executable(compat_class_gvm class_gvm_test.cpp)
novaclr_configure_target(compat_class_gvm)
target_include_directories(compat_class_gvm PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_class_gvm PRIVATE novaclr)
add_test(NAME compat_class_gvm COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_class_gvm>)
set_tests_properties(compat_class_gvm PROPERTIES TIMEOUT 360)
