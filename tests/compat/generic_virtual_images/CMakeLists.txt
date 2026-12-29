add_executable(generic_virtual_plan plan_test.cpp)
novaclr_configure_target(generic_virtual_plan)
target_include_directories(generic_virtual_plan PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(generic_virtual_plan PRIVATE novaclr)
add_test(NAME imported_generic_virtual_images COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --plan $<TARGET_FILE:generic_virtual_plan>
    --plain $<TARGET_FILE:priority_plain> --native $<TARGET_FILE:compat_priority>)
set_tests_properties(imported_generic_virtual_images PROPERTIES TIMEOUT 900)
