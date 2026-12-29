cmake_minimum_required(VERSION 3.20)
project(NovaCLRConsumer LANGUAGES C CXX)

# Configure this project separately with -DCMAKE_PREFIX_PATH=<installation>.
# C++ is enabled for linking the static runtime, even for the C11 hosts.
find_package(NovaCLR CONFIG REQUIRED)

function(add_host target source extension library)
    if(NOT TARGET NovaCLR::${library})
        message(FATAL_ERROR "Missing imported NovaCLR::${library}")
    endif()
    # Single-config verification must not silently fall back to a different CRT.
    if(CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
        string(TOUPPER "${CMAKE_BUILD_TYPE}" requested)
        get_target_property(configs NovaCLR::${library} IMPORTED_CONFIGURATIONS)
        if(NOT requested IN_LIST configs)
            message(FATAL_ERROR "No NovaCLR import for ${CMAKE_BUILD_TYPE}. Installed: ${configs}")
        endif()
    endif()
    # Compile outside the checkout so quoted includes cannot find a source header.
    set(copy "${CMAKE_CURRENT_BINARY_DIR}/${target}.${extension}")
    configure_file("${source}" "${copy}" COPYONLY)
    add_executable(${target} "${copy}")
    target_link_libraries(${target} PRIVATE NovaCLR::${library})
    set_target_properties(${target} PROPERTIES
        C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO
        CXX_STANDARD 17 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /WX /utf-8)
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror)
    endif()
endfunction()

add_host(scalar_consumer ../../scalar/scalar_consumer.c c novaclr)
add_host(batch_consumer ../../scalar/batch_consumer.c c novaclr)
add_host(context_consumer ../../../docs/examples/context_consumer.c cpp novaclr)
add_host(scalar_consumer_cpp ../../scalar/scalar_consumer.c cpp novaclr)
add_host(batch_consumer_cpp ../../scalar/batch_consumer.c cpp novaclr)
if(NOVACLR_VERIFY_ORDERS)
    foreach(lang IN ITEMS c cpp)
        add_host(orders_${lang} ../../compat/typed_sdk/orders/consumer.c ${lang} novaclr)
    endforeach()
endif()

# Report the resolved archive and include path to the relocation test.
set(paths "$<TARGET_FILE:NovaCLR::novaclr>\n$<TARGET_PROPERTY:NovaCLR::novaclr,INTERFACE_INCLUDE_DIRECTORIES>\n")
if(NOVACLR_VERIFY_SDK_EXTENSIONS)
    foreach(profile IN ITEMS bcl bcl_aot)
        # The selected target must provide the base archive and any AOT define.
        foreach(lang IN ITEMS c cpp)
            add_host(${profile}_${lang} ../../../tools/sdk/extensions/consumer.c ${lang} novaclr_${profile})
        endforeach()
        string(APPEND paths "$<TARGET_FILE:NovaCLR::novaclr_${profile}>\n")
    endforeach()
endif()
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/package-$<CONFIG>.txt"
    CONTENT "${paths}")
