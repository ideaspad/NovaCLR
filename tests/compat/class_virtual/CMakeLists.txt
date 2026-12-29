add_executable(compat_class_virtual class_virtual_test.cpp)
novaclr_configure_target(compat_class_virtual)
target_include_directories(compat_class_virtual PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_class_virtual PRIVATE novaclr)
add_test(NAME compat_class_virtual COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_class_virtual>)
set_tests_properties(compat_class_virtual PROPERTIES TIMEOUT 360)
