add_executable(compat_generic_owner_exec consumer.c)
novaclr_configure_target(compat_generic_owner_exec)
target_link_libraries(compat_generic_owner_exec PRIVATE novaclr)
add_executable(compat_generic_owner_frames frames.cpp)
novaclr_configure_target(compat_generic_owner_frames)
target_include_directories(compat_generic_owner_frames PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(compat_generic_owner_frames PRIVATE novaclr)
add_dependencies(compat_generic_owner_exec compat_generic_owner_frames)
add_test(NAME compat_generic_owner_exec COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:compat_generic_owner_exec>
    --frames $<TARGET_FILE:compat_generic_owner_frames>)
set_tests_properties(compat_generic_owner_exec PROPERTIES TIMEOUT 360)
