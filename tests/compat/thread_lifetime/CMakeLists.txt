add_executable(thread_lifetime_test thread_lifetime_test.cpp)
# Optional traced build invokes an ABI probe at an actual managed call site.
add_executable(thread_callback_test EXCLUDE_FROM_ALL thread_lifetime_test.cpp
    "${PROJECT_SOURCE_DIR}/src/vm/typed/execute.cpp")
target_compile_definitions(thread_callback_test PRIVATE NOVACLR_PRIORITY_TRACE)
foreach(target IN ITEMS thread_lifetime_test thread_callback_test)
    novaclr_configure_target(${target})
    target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(${target} PRIVATE novaclr Threads::Threads)
endforeach()
add_test(NAME thread_lifetime_differential COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    --native $<TARGET_FILE:thread_lifetime_test>
    --plain $<TARGET_FILE:priority_plain> --trace $<TARGET_FILE:compat_priority>)
set_tests_properties(thread_lifetime_differential PROPERTIES TIMEOUT 1200)
