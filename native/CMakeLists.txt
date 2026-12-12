cmake_minimum_required(VERSION 3.16)
project(DeepTerminalCore VERSION 5.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

find_package(Threads REQUIRED)

add_library(deepterminal_core SHARED
    src/terminal.cpp
    src/pty_process.cpp
    src/c_api.cpp
)

target_include_directories(deepterminal_core
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_options(deepterminal_core PRIVATE
    -Wall -Wextra -Wpedantic -O2
)

target_link_libraries(deepterminal_core PRIVATE Threads::Threads util)

set_target_properties(deepterminal_core PROPERTIES
    OUTPUT_NAME deepterminal_core
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
)

option(DT_BUILD_TESTS "Build the native core unit tests" ON)
if(DT_BUILD_TESTS)
    enable_testing()
    add_executable(deepterminal-core-test tests/core_test.cpp)
    target_link_libraries(deepterminal-core-test PRIVATE deepterminal_core)
    target_include_directories(deepterminal-core-test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    add_test(NAME native-core COMMAND deepterminal-core-test)
endif()
