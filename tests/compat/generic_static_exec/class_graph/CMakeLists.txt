add_executable(compat_class_graph consumer.c)
novaclr_configure_target(compat_class_graph)
target_link_libraries(compat_class_graph PRIVATE novaclr)
add_executable(compat_class_graph_checks checks.cpp)
novaclr_configure_target(compat_class_graph_checks)
target_include_directories(compat_class_graph_checks PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_class_graph_checks PRIVATE novaclr)
add_dependencies(compat_class_graph compat_class_graph_checks)
add_dependencies(compat_generic_static_exec compat_class_graph)
add_test(NAME compat_class_graph COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:compat_class_graph>
    --checks $<TARGET_FILE:compat_class_graph_checks>)
set_tests_properties(compat_class_graph PROPERTIES TIMEOUT 480)
