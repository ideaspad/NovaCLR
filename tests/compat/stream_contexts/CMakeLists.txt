add_test(NAME load_context_streams COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/verify.py" --native $<TARGET_FILE:priority_plain>)
add_test(NAME load_context_private_resources COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/private_resources.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_private_resources PROPERTIES TIMEOUT 900)
add_test(NAME load_context_stream_satellites COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/satellites.py" --native $<TARGET_FILE:priority_plain>)
add_test(NAME load_context_stream_versions COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/versions.py" --native $<TARGET_FILE:priority_plain>)
add_test(NAME load_context_stream_version_limits COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/versions.py" --limits --native $<TARGET_FILE:priority_plain>)
add_test(NAME load_context_stream_version_names COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/versions.py" --names --native $<TARGET_FILE:priority_plain>)
add_test(NAME load_context_stream_version_resolving COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/versions.py" --resolving --native $<TARGET_FILE:priority_plain>)
add_test(NAME load_context_stream_version_reload COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/versions.py" --reload --native $<TARGET_FILE:priority_plain>)
add_test(NAME load_context_stream_version_recovery COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/versions.py" --recovery --native $<TARGET_FILE:priority_plain>)
add_test(NAME load_context_stream_version_display COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/versions.py" --display --native $<TARGET_FILE:priority_plain>)
add_test(NAME load_context_stream_version_quoted COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/versions.py" --quoted --native $<TARGET_FILE:priority_plain>)
set_tests_properties(load_context_streams load_context_stream_satellites load_context_stream_versions
                     load_context_stream_version_limits load_context_stream_version_names
                     load_context_stream_version_resolving load_context_stream_version_reload
                     load_context_stream_version_recovery load_context_stream_version_display
                     load_context_stream_version_quoted PROPERTIES TIMEOUT 900)

# The implementation metadata is pinned to the TASK-054 Windows x64 package.
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^[Aa][Rr][Mm]")
    add_test(NAME load_context_stream_types COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/stream_types.py" --native $<TARGET_FILE:priority_plain>)
    add_test(NAME load_context_manifest_dispatch COMMAND Python3::Interpreter -B
        "${CMAKE_CURRENT_SOURCE_DIR}/manifest_dispatch.py" --native $<TARGET_FILE:priority_plain>)
    set_tests_properties(load_context_stream_types load_context_manifest_dispatch PROPERTIES TIMEOUT 900)
endif()

# A separate reference process is required for each ordering of failed lookups.
add_test(NAME loading_stream_resolution_oracle COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/resolver_reference.py")
add_test(NAME load_context_stream_version_order COMMAND Python3::Interpreter -B
    "${CMAKE_CURRENT_SOURCE_DIR}/version_order.py" --native $<TARGET_FILE:priority_plain>)
set_tests_properties(loading_stream_resolution_oracle load_context_stream_version_order PROPERTIES TIMEOUT 1200)
