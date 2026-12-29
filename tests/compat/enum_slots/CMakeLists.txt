add_executable(typed_enum_slots_check frames.cpp)
novaclr_configure_target(typed_enum_slots_check)
target_include_directories(typed_enum_slots_check PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(typed_enum_slots_check PRIVATE novaclr Threads::Threads)
add_executable(typed_enum_slots_test consumer.c)
novaclr_configure_target(typed_enum_slots_test)
target_link_libraries(typed_enum_slots_test PRIVATE novaclr)
add_dependencies(typed_enum_slots_test typed_enum_slots_check)
add_test(NAME typed_enum_slots COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:typed_enum_slots_test>
    --frames $<TARGET_FILE:typed_enum_slots_check>)
set_tests_properties(typed_enum_slots PROPERTIES TIMEOUT 600 ENVIRONMENT "Platform=AnyCPU;LIB=")
