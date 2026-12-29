add_executable(compat_imported_value_slots checks.cpp)
novaclr_configure_target(compat_imported_value_slots)
target_include_directories(compat_imported_value_slots PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_imported_value_slots PRIVATE novaclr Threads::Threads)
add_test(NAME compat_imported_value_slots COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_imported_value_slots>)
set_tests_properties(compat_imported_value_slots PROPERTIES TIMEOUT 420)
