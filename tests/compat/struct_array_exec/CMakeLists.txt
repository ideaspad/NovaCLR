add_executable(compat_struct_array_exec consumer.c)
novaclr_configure_target(compat_struct_array_exec)
target_link_libraries(compat_struct_array_exec PRIVATE novaclr)
add_executable(compat_struct_array_frames frames.cpp)
novaclr_configure_target(compat_struct_array_frames)
target_include_directories(compat_struct_array_frames PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_struct_array_frames PRIVATE novaclr Threads::Threads)
add_dependencies(compat_struct_array_exec compat_struct_array_frames)
add_test(NAME compat_struct_array_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_struct_array_exec>
    --frames $<TARGET_FILE:compat_struct_array_frames>)
set_tests_properties(compat_struct_array_exec PROPERTIES TIMEOUT 360)
