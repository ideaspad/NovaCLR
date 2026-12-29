cmake_minimum_required(VERSION 3.20)
# This standalone build never installs the instrumented executor. Link its
# object first, so the static library supplies only the other translation units.
get_filename_component(repo "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
if(NOT TARGET novaclr)
    project(NovaCLRTypedAudit LANGUAGES C CXX)
    set(BUILD_TESTING OFF)
    add_subdirectory("${repo}" runtime EXCLUDE_FROM_ALL)
endif()
set(source "${repo}/src/vm/typed/execute.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
file(READ "${source}" traced)
# Other work shares this budget. Match the instruction fetch and debit
# together, and require each loop independently so duplicates cannot mask a loss.
set(filter_site [=[while (pc >= h.filter && pc < h.handler) {
                const auto& ins = fn.code.at(pc++);
                const Location site{fn.method->token, ins.il, fn.origin};
                if (!remaining_) {
                    site.error(7, "typed instruction budget");
                }
                --remaining_;]=])
set(dispatch_site [=[while (pc < fn.code.size()) {
            const auto index = pc++;
            frame.index = index;
            const auto& ins = fn.code[index];
            const Location site{fn.method->token, ins.il, fn.origin};
            if (remaining_ == 0) {
                site.error(7, "typed instruction budget");
            }
            --remaining_;]=])
foreach(loop IN ITEMS filter dispatch)
    set(site "${${loop}_site}")
    string(FIND "${traced}" "${site}" first)
    string(FIND "${traced}" "${site}" last REVERSE)
    if(first EQUAL -1 OR NOT first EQUAL last)
        message(FATAL_ERROR "Review the typed ${loop} loop before injecting counters")
    endif()
    string(REPLACE "${site}" "${site} record_opcode(ins.op, ins.is_volatile);" traced "${traced}")
endforeach()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/traced.cpp"
    "#include <cstdint>\nvoid record_opcode(uint32_t op, bool is_volatile);\n" "${traced}")
add_executable(typed_audit audit.cpp "${CMAKE_CURRENT_BINARY_DIR}/traced.cpp")
if(MSVC AND CMAKE_GENERATOR MATCHES "^Ninja")
    file(GLOB_RECURSE novaclr_headers CONFIGURE_DEPENDS "${repo}/src/*.h" "${repo}/src/*.inc")
endif()
novaclr_configure_target(typed_audit)
# traced.cpp lives in the build tree. Keep execute.cpp's local include path.
target_include_directories(typed_audit PRIVATE "${repo}/src" "${repo}/src/vm/typed")
target_link_libraries(typed_audit PRIVATE novaclr)
