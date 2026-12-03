cmake_minimum_required(VERSION 3.21)

project(Fylix
    VERSION 0.6.0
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

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets DBus)

# Optional: KDE's KWindowSystem lets Fylix request background blur from KWin
# (Plasma on X11 and Wayland). Without it everything else still works.
option(FYLIX_ENABLE_BLUR "Request window blur through KWindowSystem when available" ON)
if(FYLIX_ENABLE_BLUR)
    find_package(KF6WindowSystem QUIET)
endif()
if(KF6WindowSystem_FOUND)
    message(STATUS "Fylix: KWindowSystem found, blur behind translucent windows enabled")
else()
    message(STATUS "Fylix: KWindowSystem not found, building without KDE blur support")
endif()

set(FYLIX_WARNING_FLAGS
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall;-Wextra;-Wpedantic;-Wconversion;-Wshadow>
)

# All application code except main() lives in a static library so that the
# tests exercise exactly the same code that ships in the executable.
add_library(fylix_core STATIC
    src/mainwindow/MainWindow.cpp
    src/mainwindow/MainWindow.h

    src/filesystem/Archive.cpp
    src/filesystem/Archive.h
    src/filesystem/DirectoryModel.cpp
    src/filesystem/DirectoryModel.h
    src/filesystem/FileClipboard.cpp
    src/filesystem/FileClipboard.h
    src/filesystem/FileOperations.cpp
    src/filesystem/FileOperations.h
    src/filesystem/Jobs.cpp
    src/filesystem/Jobs.h
    src/filesystem/RecentItems.cpp
    src/filesystem/RecentItems.h
    src/filesystem/Search.cpp
    src/filesystem/Search.h
    src/filesystem/Trash.cpp
    src/filesystem/Trash.h
    src/filesystem/UndoManager.cpp
    src/filesystem/UndoManager.h
    src/filesystem/PathUtils.cpp
    src/filesystem/PathUtils.h

    src/ui/FileBrowser.cpp
    src/ui/FileBrowser.h
    src/ui/BrowserTab.cpp
    src/ui/BrowserTab.h
    src/ui/Sidebar.cpp
    src/ui/Sidebar.h

    src/ui/Icons.cpp
    src/ui/Icons.h
    src/ui/ItemDelegates.cpp
    src/ui/ItemDelegates.h
    src/ui/FileBrowserExtras.cpp
    src/ui/FileChooserDialog.cpp
    src/ui/FileChooserDialog.h
    src/ui/FileDialogs.cpp
    src/ui/FileDialogs.h
    src/ui/PathBar.cpp
    src/ui/PathBar.h
    src/ui/PathListModel.cpp
    src/ui/PathListModel.h
    src/ui/PropertiesDialog.cpp
    src/ui/PropertiesDialog.h
    src/ui/SettingsDialog.cpp
    src/ui/SettingsDialog.h

    src/platform/DesktopApps.cpp
    src/platform/DesktopApps.h
    src/platform/Devices.cpp
    src/platform/Devices.h
    src/platform/Network.cpp
    src/platform/Network.h
    src/platform/Portal.cpp
    src/platform/Portal.h
    src/platform/WindowEffects.cpp
    src/platform/WindowEffects.h

    src/themes/ThemeManager.cpp
    src/themes/ThemeManager.h
)

target_include_directories(fylix_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(fylix_core PUBLIC Qt6::Widgets Qt6::DBus)
if(KF6WindowSystem_FOUND)
    target_link_libraries(fylix_core PRIVATE KF6::WindowSystem)
    target_compile_definitions(fylix_core PRIVATE FYLIX_HAVE_KWINDOWSYSTEM)
endif()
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

# File dialogs for other apps: used once the user picks Fylix as the
# FileChooser in portals.conf (Configure > Use Fylix for File Dialogs).
configure_file(packaging/portal/org.freedesktop.impl.portal.desktop.fylix.service.in
    org.freedesktop.impl.portal.desktop.fylix.service @ONLY)
install(
    FILES "${CMAKE_CURRENT_BINARY_DIR}/org.freedesktop.impl.portal.desktop.fylix.service"
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/dbus-1/services"
)
install(
    FILES packaging/portal/fylix.portal
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/xdg-desktop-portal/portals"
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
        tst_appearance
        tst_fileoperations
        tst_archive
        tst_desktopapps
        tst_fileactions
        tst_features
        tst_portal
        tst_stress
    )

    foreach(test_name IN LISTS FYLIX_TESTS)
        add_executable(${test_name} tests/${test_name}.cpp)
        target_link_libraries(${test_name} PRIVATE fylix_core Qt6::Test)
        target_compile_definitions(${test_name} PRIVATE FYLIX_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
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
