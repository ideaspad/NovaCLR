add_executable(compat_thread_class_vectors checks.cpp)
novaclr_configure_target(compat_thread_class_vectors)
target_include_directories(compat_thread_class_vectors PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_thread_class_vectors PRIVATE novaclr Threads::Threads)
add_test(NAME compat_thread_class_vectors COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_thread_class_vectors>)
set_tests_properties(compat_thread_class_vectors PROPERTIES TIMEOUT 420)
