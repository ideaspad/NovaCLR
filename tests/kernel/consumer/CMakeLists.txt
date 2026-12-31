cmake_minimum_required(VERSION 3.20)
project(NovaCLRConsumer LANGUAGES C)

# Limit discovery to the install tree selected by the caller.
find_package(NovaCLR CONFIG REQUIRED PATHS ${CMAKE_PREFIX_PATH} NO_DEFAULT_PATH)
add_executable(novaclr_consumer main.c)
set_target_properties(novaclr_consumer PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
if(MSVC)
    target_compile_options(novaclr_consumer PRIVATE /W4 /WX /utf-8)
    # A localized /showIncludes prefix can leave Ninja with an empty depfile.
    # This sample has one translation unit. Keep the consumed header explicit
    # and collect the compiler's own report when validating a package.
    get_target_property(api_includes NovaCLR::novaclr INTERFACE_INCLUDE_DIRECTORIES)
    set_property(SOURCE main.c APPEND PROPERTY OBJECT_DEPENDS "${api_includes}/novaclr/api.h")
    option(NOVACLR_CONSUMER_REPORT "Collect the actual MSVC /sourceDependencies report" OFF)
    if(NOVACLR_CONSUMER_REPORT)
        target_compile_options(novaclr_consumer PRIVATE /sourceDependencies
            "${CMAKE_CURRENT_BINARY_DIR}/consumer-deps.json")
    endif()
else()
    # Only the link step needs the C++ runtime. main.c must remain a C input.
    enable_language(CXX)
    set_property(TARGET novaclr_consumer PROPERTY LINKER_LANGUAGE CXX)
    target_compile_options(novaclr_consumer PRIVATE -Wall -Wextra -Werror)
endif()
target_link_libraries(novaclr_consumer PRIVATE NovaCLR::novaclr Threads::Threads)
enable_testing()
add_test(NAME kernel.consumer COMMAND novaclr_consumer)
set_tests_properties(kernel.consumer PROPERTIES TIMEOUT 20)
