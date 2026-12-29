add_executable(typed_frames_host host.c)
novaclr_configure_target(typed_frames_host)
target_link_libraries(typed_frames_host PRIVATE novaclr)

add_executable(typed_frames_test frames_test.cpp flow_cases.cpp sequence_cases.cpp)
novaclr_configure_target(typed_frames_test)
target_include_directories(typed_frames_test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_frames_test PRIVATE novaclr Threads::Threads)
add_dependencies(typed_frames_test typed_frames_host)
add_test(NAME typed_frames_verifier COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    "$<TARGET_FILE:typed_frames_test>" "$<TARGET_FILE:typed_frames_host>")
set_tests_properties(typed_frames_verifier PROPERTIES TIMEOUT 300)
