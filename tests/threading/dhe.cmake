# Included from tests/dhe so both executables share its generated baseline.
list(GET dlls 2 multiply)
add_executable(novaclr_thread_dhe_test "${CMAKE_CURRENT_LIST_DIR}/dhe_test.cpp"
    ../../tools/dhe/analyze.cpp ../../src/vm/routing/session.cpp "${generated}")
add_dependencies(novaclr_thread_dhe_test novaclr_dhe_fixtures)
target_link_libraries(novaclr_thread_dhe_test PRIVATE novaclr_aot_bridge Threads::Threads)
target_include_directories(novaclr_thread_dhe_test PRIVATE ../../tools)
novaclr_configure_target(novaclr_thread_dhe_test)
add_test(NAME thread_dhe COMMAND novaclr_thread_dhe_test "${baseline}" "${multiply}")
set_tests_properties(thread_dhe PROPERTIES TIMEOUT 90)
