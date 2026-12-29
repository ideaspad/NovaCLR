get_filename_component(compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
find_program(NOVACLR_DUMPBIN dumpbin HINTS "${compiler_dir}" REQUIRED)
set(legacy_root "${CMAKE_CURRENT_LIST_DIR}")
list(GET dlls 2 legacy_candidate)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}/Rules.cs")
file(READ "${source}/Rules.cs" rules)
string(REPLACE "Tick(int p) => Damage(p)" "Tick(int p) => Damage(10)" constant "${rules}")
if(constant STREQUAL rules)
    message(FATAL_ERROR "Review changed V08 constant-argument fixture")
endif()
foreach(variant BASE MULTIPLY)
    set(dir "${CMAKE_CURRENT_BINARY_DIR}/constant/${variant}")
    set(constant_${variant} "${dir}/bin/Release/net10.0/Rules.dll")
    configure_file("${source}/Rules.csproj" "${dir}/Rules.csproj" COPYONLY)
    file(GENERATE OUTPUT "${dir}/Rules.cs" CONTENT "${constant}")
    add_custom_command(OUTPUT "${constant_${variant}}"
        COMMAND "${DHE_DOTNET}" build "${dir}/Rules.csproj" -c Release
            --disable-build-servers -p:NuGetAudit=false -p:Platform=AnyCPU
            "-p:Variant=${variant}" -o "${dir}/bin/Release/net10.0" -v:q
        DEPENDS "${dir}/Rules.cs" "${dir}/Rules.csproj" VERBATIM)
endforeach()
set(constant_cpp "${CMAKE_CURRENT_BINARY_DIR}/constant.cpp")
add_custom_command(OUTPUT "${constant_cpp}"
    COMMAND novaclr_aotc "${constant_BASE}" "${constant_cpp}" native
    DEPENDS novaclr_aotc "${constant_BASE}" VERBATIM)
add_custom_target(novaclr_folded_fixtures DEPENDS "${constant_BASE}" "${constant_MULTIPLY}")

foreach(mode direct inline folded)
    if(mode STREQUAL "folded")
        set(input_cpp "${constant_cpp}")
        set(input_base "${constant_BASE}")
        set(input_patch "${constant_MULTIPLY}")
        set(fixtures_target novaclr_folded_fixtures)
    else()
        set(input_cpp "${generated}")
        set(input_base "${baseline}")
        set(input_patch "${legacy_candidate}")
        set(fixtures_target novaclr_dhe_fixtures)
    endif()
    set(target "novaclr_legacy_${mode}")
    set(old "${CMAKE_CURRENT_BINARY_DIR}/legacy_${mode}.cpp")
    add_custom_command(OUTPUT "${old}"
        COMMAND Python3::Interpreter -B "${legacy_root}/generate.py" "${input_cpp}" "${old}" "${mode}"
        DEPENDS "${input_cpp}" "${legacy_root}/generate.py" VERBATIM)
    add_executable(${target} "${legacy_root}/legacy_test.cpp" "${old}"
        ../../tools/dhe/analyze.cpp ../../src/vm/routing/session.cpp)
    add_dependencies(${target} ${fixtures_target})
    target_link_libraries(${target} PRIVATE novaclr_aot_bridge)
    target_include_directories(${target} PRIVATE ../../tools)
    novaclr_configure_target(${target})
    target_compile_options(${target} PRIVATE /O2 /Ob2 /GL)
    target_link_options(${target} PRIVATE /LTCG /INCREMENTAL:NO /OPT:NOICF)
    add_test(NAME "dhe_legacy_${mode}" COMMAND Python3::Interpreter -B
        "${legacy_root}/verify.py" "${NOVACLR_DUMPBIN}" "$<TARGET_FILE:${target}>"
        "${input_base}" "${input_patch}" "${mode}")
    set_tests_properties("dhe_legacy_${mode}" PROPERTIES TIMEOUT 120)
endforeach()
