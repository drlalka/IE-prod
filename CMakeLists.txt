cmake_minimum_required(VERSION 3.25)
project(p2p-messenger LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# ── App Icon (macOS) ──────────────────────────────────────────────────────────
set(APP_ICON_MACOS "${CMAKE_CURRENT_SOURCE_DIR}/resources/AppIcon.icns")
if(APPLE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
         AND NOT EXISTS "${APP_ICON_MACOS}")
    message(STATUS "Converting icon.png → AppIcon.icns …")
    set(_ICONSET_DIR "${CMAKE_CURRENT_BINARY_DIR}/AppIcon.iconset")
    file(MAKE_DIRECTORY "${_ICONSET_DIR}")
    foreach(_SIZE 16 32 64 128 256 512)
        math(EXPR _SIZE2 "${_SIZE} * 2")
        execute_process(COMMAND /usr/bin/sips -z ${_SIZE} ${_SIZE}
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
            --out "${_ICONSET_DIR}/icon_${_SIZE}x${_SIZE}.png"
            OUTPUT_QUIET ERROR_QUIET)
        execute_process(COMMAND /usr/bin/sips -z ${_SIZE2} ${_SIZE2}
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
            --out "${_ICONSET_DIR}/icon_${_SIZE}x${_SIZE}@2x.png"
            OUTPUT_QUIET ERROR_QUIET)
    endforeach()
    execute_process(COMMAND /usr/bin/iconutil -c icns "${_ICONSET_DIR}"
        -o "${APP_ICON_MACOS}" OUTPUT_QUIET ERROR_QUIET)
endif()

find_package(PkgConfig QUIET)

# ── libsodium ─────────────────────────────────────────────────────────────────
# При кросс-компиляции пути передаются напрямую через -DSODIUM_INCLUDE_DIRS / -DSODIUM_LIBRARIES
if(DEFINED SODIUM_INCLUDE_DIRS AND DEFINED SODIUM_LIBRARIES)
    message(STATUS "libsodium: using provided paths (${SODIUM_LIBRARIES})")
elseif(PkgConfig_FOUND)
    pkg_check_modules(SODIUM REQUIRED libsodium)
else()
    message(FATAL_ERROR "libsodium not found: provide -DSODIUM_INCLUDE_DIRS and -DSODIUM_LIBRARIES")
endif()

# ── Windows icon resource ──────────────────────────────────────────────────
if(WIN32 AND DEFINED APP_ICON_WINDOWS AND EXISTS "${APP_ICON_WINDOWS}")
    set(WIN_RC_SOURCE "${APP_ICON_WINDOWS}")
else()
    set(WIN_RC_SOURCE "")
endif()

find_package(Qt6 REQUIRED COMPONENTS
        Core Widgets Network Multimedia MultimediaWidgets Bluetooth Sql
)

qt_add_executable(p2p-messenger
        MACOSX_BUNDLE
        ${WIN_RC_SOURCE}
        resources/resources.qrc
        src/main.cpp
        src/Identity.cpp
        src/Crypto.cpp
        src/Transport.cpp
        src/Protocol.cpp
        src/Storage.cpp
        src/BluetoothRelay.cpp
        src/FileTransfer.cpp
        src/CallManager.cpp
        src/VideoManager.cpp
        src/MainWindow.cpp
        src/ChatWidget.cpp
        src/SettingsDialog.cpp
        src/AppController.cpp
)

target_include_directories(p2p-messenger PRIVATE
        src
        ${SODIUM_INCLUDE_DIRS}
)

if(SODIUM_LIBRARY_DIRS)
    target_link_directories(p2p-messenger PRIVATE ${SODIUM_LIBRARY_DIRS})
endif()

target_link_libraries(p2p-messenger PRIVATE
        Qt6::Core Qt6::Widgets Qt6::Network
        Qt6::Multimedia Qt6::MultimediaWidgets Qt6::Bluetooth Qt6::Sql
        ${SODIUM_LIBRARIES}
)
if(WIN32)
    target_link_libraries(p2p-messenger PRIVATE ws2_32)
else()
    target_link_libraries(p2p-messenger PRIVATE pthread)
endif()

set_target_properties(p2p-messenger PROPERTIES
        OUTPUT_NAME "P2PMessenger"
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "P2P Messenger"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.p2p.messenger"
        MACOSX_BUNDLE_ICON_FILE "AppIcon"
        WIN32_EXECUTABLE TRUE
)

# Bundle the .icns into Resources/ if it exists
if(APPLE AND EXISTS "${APP_ICON_MACOS}")
    target_sources(p2p-messenger PRIVATE "${APP_ICON_MACOS}")
    set_source_files_properties("${APP_ICON_MACOS}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources")
endif()

include(GNUInstallDirs)
install(TARGETS p2p-messenger
        BUNDLE DESTINATION .
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
