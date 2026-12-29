add_library(novaclr_aot_bridge STATIC ../../src/aot/bridge.cpp)
novaclr_configure_target(novaclr_aot_bridge)
target_include_directories(novaclr_aot_bridge PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/../../src")
target_link_libraries(novaclr_aot_bridge PUBLIC novaclr)

add_executable(novaclr_aotc emit.cpp)
novaclr_configure_target(novaclr_aotc)
target_link_libraries(novaclr_aotc PRIVATE novaclr_aot_bridge)

if(NOVACLR_AOT_TESTS)
    add_subdirectory(../../tests/aot aot_test)
endif()
