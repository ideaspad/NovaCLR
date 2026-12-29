# Only the development package opts in to the pinned Windows x64 profiles.
if(NOT MSVC OR NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "SDK extensions require Windows x64 MSVC")
endif()

set(scalar_dir "${PROJECT_BINARY_DIR}/tools/aot/aot_test")
set(scalar_source "${scalar_dir}/scalar.cpp")
set(scalar_dll "${scalar_dir}/fixture/bin/Release/net10.0/Scalar.dll")
set_source_files_properties("${scalar_source}" PROPERTIES GENERATED TRUE)
add_library(novaclr_bcl STATIC extensions.cpp)
add_library(novaclr_bcl_aot STATIC extensions.cpp ../../../src/aot/bridge.cpp "${scalar_source}")
# One owner for the generated translation unit, shared with the bridge test.
add_dependencies(novaclr_bcl_aot aot_test)
target_compile_definitions(novaclr_bcl_aot PUBLIC NOVACLR_WITH_AOT=1)
foreach(target IN ITEMS novaclr_bcl novaclr_bcl_aot)
    novaclr_configure_target(${target})
    # full_sdk.py enables /Z7 for every library in a symbol build.
    # Do not put private source paths into ordinary extension archives.
    target_include_directories(${target} PRIVATE ../../../src PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
        "$<INSTALL_INTERFACE:include>")
    target_link_libraries(${target} PUBLIC novaclr)
    # The profiles own the same activation state and export overlapping symbols.
    # Reject linking both even when the static linker would silently select one.
    set_property(TARGET ${target} PROPERTY INTERFACE_NOVACLR_SDK_PROFILE "${target}")
    set_property(TARGET ${target} APPEND PROPERTY COMPATIBLE_INTERFACE_STRING NOVACLR_SDK_PROFILE)
    install(TARGETS ${target} EXPORT NovaCLRTargets ARCHIVE DESTINATION lib)
endforeach()
install(FILES novaclr_extensions.h DESTINATION include)

function(sdk_consumer target library)
    add_executable(${target} consumer.c)
    novaclr_configure_target(${target})
    target_compile_options(${target} PRIVATE /Z7)
    target_link_options(${target} PRIVATE /DEBUG:FULL /INCREMENTAL:NO)
    target_link_libraries(${target} PRIVATE ${library})
    add_test(NAME ${target} COMMAND ${target} "${corelib}" ${ARGN})
    set_tests_properties(${target} PROPERTIES TIMEOUT 120)
endfunction()

sdk_consumer(sdk_corelib_consumer novaclr_bcl)
target_compile_definitions(sdk_corelib_consumer PRIVATE NOVACLR_BCL_ONLY=1)
sdk_consumer(sdk_bcl_consumer novaclr_bcl "${probe}")
sdk_consumer(sdk_bcl_aot_consumer novaclr_bcl_aot "${probe}" "${scalar_dll}")
set_tests_properties(sdk_bcl_consumer sdk_bcl_aot_consumer PROPERTIES FIXTURES_REQUIRED probe)
