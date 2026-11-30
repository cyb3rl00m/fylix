cmake_minimum_required(VERSION 3.21)

project(Fylix
    VERSION 0.1.0
    DESCRIPTION "A modern, lightweight Linux file manager"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

include(GNUInstallDirs)
include(CTest)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets)

set(FYLIX_WARNING_FLAGS
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall;-Wextra;-Wpedantic;-Wconversion;-Wshadow>
)

# All application code except main() lives in a static library so that the
# tests exercise exactly the same code that ships in the executable.
add_library(fylix_core STATIC
    src/mainwindow/MainWindow.cpp
    src/mainwindow/MainWindow.h

    src/filesystem/DirectoryModel.cpp
    src/filesystem/DirectoryModel.h
    src/filesystem/PathUtils.cpp
    src/filesystem/PathUtils.h

    src/ui/FileBrowser.cpp
    src/ui/FileBrowser.h
    src/ui/BrowserTab.cpp
    src/ui/BrowserTab.h
    src/ui/Sidebar.cpp
    src/ui/Sidebar.h

    src/themes/ThemeManager.cpp
    src/themes/ThemeManager.h
)

target_include_directories(fylix_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(fylix_core PUBLIC Qt6::Widgets)
target_compile_options(fylix_core PRIVATE ${FYLIX_WARNING_FLAGS})

add_executable(fylix
    src/main.cpp
    resources/fylix.qrc
)

target_link_libraries(fylix PRIVATE fylix_core)

target_compile_definitions(fylix PRIVATE
    FYLIX_VERSION="${PROJECT_VERSION}"
)

target_compile_options(fylix PRIVATE ${FYLIX_WARNING_FLAGS})

set_target_properties(fylix PROPERTIES
    OUTPUT_NAME "fylix"
)

install(
    TARGETS fylix
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

install(
    FILES packaging/fylix.desktop
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications"
)

install(
    FILES resources/icons/fylix.svg
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps"
)

if(BUILD_TESTING)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Test)

    set(FYLIX_TESTS
        tst_directorymodel
        tst_pathutils
        tst_browsertab
        tst_filebrowser
        tst_sidebar
        tst_mainwindow
        tst_stress
    )

    foreach(test_name IN LISTS FYLIX_TESTS)
        add_executable(${test_name} tests/${test_name}.cpp)
        target_link_libraries(${test_name} PRIVATE fylix_core Qt6::Test)
        target_compile_options(${test_name} PRIVATE
            $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall;-Wextra;-Wpedantic>
        )
        add_test(NAME ${test_name} COMMAND ${test_name})
        set_tests_properties(${test_name} PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
            TIMEOUT 120
        )
    endforeach()
endif()
