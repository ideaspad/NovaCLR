cmake_minimum_required(VERSION 3.20)
project(InstalledSdkConsumer LANGUAGES C CXX)

find_package(NovaCLR CONFIG REQUIRED PATHS "${CMAKE_PREFIX_PATH}" NO_DEFAULT_PATH)
add_executable(sdk_consumer main.cpp check.c)
target_compile_features(sdk_consumer PRIVATE c_std_11 cxx_std_17)
target_compile_options(sdk_consumer PRIVATE /W4 /WX /utf-8)
target_compile_definitions(sdk_consumer PRIVATE EXPECT_EXPORTED_FLAGS)
target_link_libraries(sdk_consumer PRIVATE NovaCLR::novaclr)
