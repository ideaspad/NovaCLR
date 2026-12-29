add_executable(typed_linked_enum_frames enum_frames.cpp)
novaclr_configure_target(typed_linked_enum_frames)
target_include_directories(typed_linked_enum_frames PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_linked_enum_frames PRIVATE novaclr Threads::Threads)

add_executable(typed_linked_frames_test consumer.c)
novaclr_configure_target(typed_linked_frames_test)
target_link_libraries(typed_linked_frames_test PRIVATE novaclr)
add_dependencies(typed_linked_frames_test typed_linked_enum_frames)
add_test(NAME typed_linked_frames COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:typed_linked_frames_test>
    --frames $<TARGET_FILE:typed_linked_enum_frames>)
set_tests_properties(typed_linked_frames PROPERTIES TIMEOUT 480)
