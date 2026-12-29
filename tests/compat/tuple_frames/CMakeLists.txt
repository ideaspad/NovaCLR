add_executable(typed_tuple_frames_check frames.cpp)
novaclr_configure_target(typed_tuple_frames_check)
target_include_directories(typed_tuple_frames_check PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_tuple_frames_check PRIVATE novaclr Threads::Threads)
add_executable(typed_tuple_frames_test consumer.c)
novaclr_configure_target(typed_tuple_frames_test)
target_link_libraries(typed_tuple_frames_test PRIVATE novaclr)
add_dependencies(typed_tuple_frames_test typed_tuple_frames_check)
add_test(NAME typed_tuple_frames COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:typed_tuple_frames_test>
    --frames $<TARGET_FILE:typed_tuple_frames_check> --explicit)
set_tests_properties(typed_tuple_frames PROPERTIES TIMEOUT 600 ENVIRONMENT "Platform=AnyCPU;LIB=")
