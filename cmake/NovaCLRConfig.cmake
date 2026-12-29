include(CMakeFindDependencyMacro)
find_dependency(Threads)
include("${CMAKE_CURRENT_LIST_DIR}/NovaCLRTargets.cmake")

# Multi-config installs need distinct archive names (e.g. CMAKE_DEBUG_POSTFIX=d).
# If two export fragments name the same file, one configuration was overwritten.
function(_novaclr_check_imports)
    set(requested "${CMAKE_CONFIGURATION_TYPES}")
    if(NOT requested)
        set(requested "${CMAKE_BUILD_TYPE}")
    endif()
    foreach(name IN ITEMS novaclr novaclr_bcl novaclr_bcl_aot)
        set(target "NovaCLR::${name}")
        if(NOT TARGET ${target})
            continue()
        endif()
        get_target_property(configs ${target} IMPORTED_CONFIGURATIONS)
        list(REMOVE_DUPLICATES configs)
        set(archives)
        foreach(config IN LISTS configs)
            get_target_property(archive ${target} IMPORTED_LOCATION_${config})
            if(WIN32)
                string(TOLOWER "${archive}" archive)
            endif()
            if(archive IN_LIST archives)
                set(NovaCLR_FOUND FALSE PARENT_SCOPE)
                set(NovaCLR_NOT_FOUND_MESSAGE
                    "${target} configurations share an archive. Reinstall into separate prefixes or use distinct configuration postfixes."
                    PARENT_SCOPE)
                return()
            endif()
            list(APPEND archives "${archive}")
        endforeach()
        # Do not silently fall back to a different CRT. Honor a caller's explicit
        # CMAKE_MAP_IMPORTED_CONFIG_<CONFIG> and unconfigured producer builds.
        foreach(config IN LISTS requested)
            string(TOUPPER "${config}" key)
            get_property(mapped TARGET ${target} PROPERTY MAP_IMPORTED_CONFIG_${key} SET)
            if(NOT mapped AND NOT key IN_LIST configs AND NOT "NOCONFIG" IN_LIST configs)
                set(NovaCLR_FOUND FALSE PARENT_SCOPE)
                set(NovaCLR_NOT_FOUND_MESSAGE
                    "No NovaCLR import for ${config} on ${target}. Installed: ${configs}. Select matching CMAKE_BUILD_TYPE or CMAKE_CONFIGURATION_TYPES."
                    PARENT_SCOPE)
                return()
            endif()
        endforeach()
    endforeach()
endfunction()
_novaclr_check_imports()
