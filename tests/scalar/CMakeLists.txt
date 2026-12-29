# Standalone consumer. Copy this file and the two *_consumer.c files outside
# the checkout, then configure with the installed prefix and original Probe.dll.
cmake_minimum_required(VERSION 3.20)
project(NovaCLRScalarConsumer LANGUAGES C CXX)

set(NOVACLR_PREFIX "" CACHE PATH "NovaCLR installation matching the chosen configuration")
set(NOVACLR_PROBE "" CACHE FILEPATH "Original Probe.dll from the fixture build")
if(NOT IS_ABSOLUTE "${NOVACLR_PREFIX}" OR NOT IS_ABSOLUTE "${NOVACLR_PROBE}")
    message(FATAL_ERROR "Supply absolute paths for NOVACLR_PREFIX and NOVACLR_PROBE")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/novaclr.h")
    message(FATAL_ERROR "A local novaclr.h would shadow the installed header")
endif()

set(archive "${NOVACLR_PREFIX}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}novaclr${CMAKE_STATIC_LIBRARY_SUFFIX}")
foreach(input IN ITEMS "${NOVACLR_PREFIX}/include/novaclr.h" "${archive}" "${NOVACLR_PROBE}")
    if(NOT EXISTS "${input}" OR IS_DIRECTORY "${input}")
        message(FATAL_ERROR "Missing consumer input: ${input}")
    endif()
endforeach()

add_library(NovaCLR::novaclr STATIC IMPORTED)
set_target_properties(NovaCLR::novaclr PROPERTIES
    IMPORTED_LOCATION "${archive}"
    INTERFACE_INCLUDE_DIRECTORIES "${NOVACLR_PREFIX}/include"
    IMPORTED_LINK_INTERFACE_LANGUAGES CXX)

enable_testing()
foreach(consumer IN ITEMS scalar_consumer batch_consumer)
    add_executable(${consumer} ${consumer}.c)
    # Compile the public interface as C11. The static implementation needs the C++ runtime.
    set_target_properties(${consumer} PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO LINKER_LANGUAGE CXX)
    if(MSVC)
        target_compile_options(${consumer} PRIVATE /W4 /WX /utf-8)
    else()
        target_compile_options(${consumer} PRIVATE -Wall -Wextra -Werror)
    endif()
    target_link_libraries(${consumer} PRIVATE NovaCLR::novaclr)
    add_test(NAME ${consumer} COMMAND ${consumer} "${NOVACLR_PROBE}")
endforeach()
