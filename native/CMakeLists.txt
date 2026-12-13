cmake_minimum_required(VERSION 3.16)
project(DeepTerminalCore VERSION 6.0.0 LANGUAGES CXX)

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
option(DT_BUILD_QT "Build the Qt6 frontend" ON)

if(DT_BUILD_QT)
    find_package(Qt6 6.4 COMPONENTS Widgets QUIET)
    if(Qt6_FOUND)
        set(CMAKE_AUTOMOC ON)
        add_executable(deepterminal-qt
            qt/main.cpp
            qt/apppaths.cpp
            qt/qtconfig.cpp
            qt/shellprofile.cpp
            qt/dtinfo.cpp
            qt/terminalwidget.cpp
            qt/finddialog.cpp
            qt/settingsdialog.cpp
            qt/mainwindow.cpp
        )
        target_link_libraries(deepterminal-qt PRIVATE deepterminal_core Qt6::Widgets)
        target_include_directories(deepterminal-qt PRIVATE
            ${CMAKE_CURRENT_SOURCE_DIR}/include
            ${CMAKE_CURRENT_SOURCE_DIR}/src
            ${CMAKE_CURRENT_SOURCE_DIR}/qt
        )
        target_compile_options(deepterminal-qt PRIVATE -Wall -Wextra)
        set_target_properties(deepterminal-qt PROPERTIES
            OUTPUT_NAME deepterminal-qt
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
            BUILD_RPATH "$ORIGIN"
            INSTALL_RPATH "$ORIGIN"
        )
        if(DT_BUILD_TESTS)
            add_executable(deepterminal-qt-test
                qt/tests/qt_test.cpp
                qt/apppaths.cpp
                qt/qtconfig.cpp
                qt/shellprofile.cpp
                qt/dtinfo.cpp
                qt/terminalwidget.cpp
                qt/finddialog.cpp
                qt/settingsdialog.cpp
                qt/mainwindow.cpp
            )
            target_link_libraries(deepterminal-qt-test PRIVATE deepterminal_core Qt6::Widgets)
            target_include_directories(deepterminal-qt-test PRIVATE
                ${CMAKE_CURRENT_SOURCE_DIR}/include
                ${CMAKE_CURRENT_SOURCE_DIR}/src
                ${CMAKE_CURRENT_SOURCE_DIR}/qt
            )
            set_target_properties(deepterminal-qt-test PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
            )
            add_test(NAME qt-frontend COMMAND deepterminal-qt-test)
            set_tests_properties(qt-frontend PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/qt-test-config"
                TIMEOUT 60
            )
        endif()
        message(STATUS "Qt6 ${Qt6_VERSION} frontend enabled")
    else()
        message(WARNING "Qt6 Widgets not found; the C++ GUI will not be built")
    endif()
endif()
if(DT_BUILD_TESTS)
    enable_testing()
    add_executable(deepterminal-core-test tests/core_test.cpp)
    target_link_libraries(deepterminal-core-test PRIVATE deepterminal_core)
    target_include_directories(deepterminal-core-test PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    add_test(NAME native-core COMMAND deepterminal-core-test)
endif()
