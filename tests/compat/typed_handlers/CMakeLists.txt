add_executable(typed_handlers_plan plan_test.cpp)
novaclr_configure_target(typed_handlers_plan)
target_include_directories(typed_handlers_plan PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_handlers_plan PRIVATE novaclr)
add_executable(compat_typed_handlers consumer.c)
novaclr_configure_target(compat_typed_handlers)
target_link_libraries(compat_typed_handlers PRIVATE novaclr)
add_dependencies(compat_typed_handlers typed_handlers_plan)
add_test(NAME compat_typed_handlers COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_typed_handlers>
    --plan $<TARGET_FILE:typed_handlers_plan>)
set_tests_properties(compat_typed_handlers PROPERTIES TIMEOUT 360)
