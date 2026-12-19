cmake_minimum_required(VERSION 3.21)

project(CherryLinkDesktop
    VERSION 1.0.4
    DESCRIPTION "Cross-platform CMSIS-DAP v2, Flash/EEPROM Programmer & Serial Tool"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

option(CHERRYLINK_USE_QWINDOWKIT "Use QWindowKit for native frameless window integration" ON)
option(CHERRYLINK_BUILD_TESTS "Build protocol unit tests" ON)
set(CHERRYLINK_QT_MAJOR "AUTO" CACHE STRING "Qt major version: AUTO, 5, or 6")

set(QT_NO_PRIVATE_MODULE_WARNING ON)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)

if(CHERRYLINK_QT_MAJOR STREQUAL "5")
    find_package(Qt5 5.15 REQUIRED COMPONENTS
        Core
        Gui
        Widgets
        Svg
        SerialPort
        Network
    )
    find_package(Qt5 5.15 QUIET COMPONENTS
        LinguistTools
        CorePrivate
        GuiPrivate
        WidgetsPrivate
    )
    set(QT_VERSION_MAJOR 5)
elseif(CHERRYLINK_QT_MAJOR STREQUAL "6")
    find_package(Qt6 REQUIRED COMPONENTS
        Core
        Gui
        Widgets
        Svg
        SerialPort
        Network
    )
    find_package(Qt6 QUIET COMPONENTS
        LinguistTools
        CorePrivate
        GuiPrivate
        WidgetsPrivate
    )
    set(QT_VERSION_MAJOR 6)
else()
    find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core)
    find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS
        Core
        Gui
        Widgets
        Svg
        SerialPort
        Network
    )
    find_package(Qt${QT_VERSION_MAJOR} QUIET COMPONENTS
        LinguistTools
        CorePrivate
        GuiPrivate
        WidgetsPrivate
    )
endif()

# QWindowKit frameless window integration
set(CHERRYLINK_HAS_QWINDOWKIT 0)
if(CHERRYLINK_USE_QWINDOWKIT)
    find_package(QWindowKit QUIET)
    if(QWindowKit_FOUND)
        set(CHERRYLINK_HAS_QWINDOWKIT 1)
    else()
        include(FetchContent)
        set(QWINDOWKIT_BUILD_WIDGETS ON CACHE BOOL "" FORCE)
        set(QWINDOWKIT_BUILD_QUICK OFF CACHE BOOL "" FORCE)
        set(QWINDOWKIT_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(QWINDOWKIT_BUILD_STATIC ON CACHE BOOL "" FORCE)
        FetchContent_Declare(
            QWindowKit
            GIT_REPOSITORY https://github.com/stdware/qwindowkit.git
            GIT_TAG main
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(QWindowKit)
        if(TARGET QWindowKit::Widgets)
            set(CHERRYLINK_HAS_QWINDOWKIT 1)
        endif()
    endif()
endif()

# Required libusb-1.0 detection (Stage 3+ transport layer)
if(LIBUSB_INCLUDE_DIR AND LIBUSB_LIBRARY)
    message(STATUS "Using explicit libusb-1.0: ${LIBUSB_LIBRARY}")
else()
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(LIBUSB REQUIRED IMPORTED_TARGET libusb-1.0)
    else()
        find_path(LIBUSB_INCLUDE_DIR NAMES libusb.h PATH_SUFFIXES libusb-1.0)
        find_library(LIBUSB_LIBRARY NAMES libusb-1.0 usb-1.0)
        if(NOT LIBUSB_INCLUDE_DIR OR NOT LIBUSB_LIBRARY)
            message(FATAL_ERROR "libusb-1.0 is required")
        endif()
    endif()
endif()

set(CHERRYLINK_SOURCES
    src/main.cpp
    src/core/HardwareTypes.h
    src/core/AppConfig.h
    src/core/AppConfig.cpp
    src/core/AppLog.h
    src/core/AppLog.cpp
    src/core/DeviceManager.h
    src/core/DeviceManager.cpp
    src/transport/UsbDeviceInfo.h
    src/transport/UsbBulkTransport.h
    src/transport/UsbBulkTransport.cpp
    src/protocol/DapProtocol.h
    src/protocol/DapProtocol.cpp
    src/protocol/FirmwareImage.h
    src/protocol/FirmwareImage.cpp
    src/protocol/BootloaderProtocol.h
    src/protocol/BootloaderProtocol.cpp
    src/protocol/ProgrammerProtocol.h
    src/protocol/ProgrammerProtocol.cpp
    src/app/ThemeManager.h
    src/app/ThemeManager.cpp
    src/app/TranslationManager.h
    src/app/TranslationManager.cpp
    src/app/TitleBar.h
    src/app/TitleBar.cpp
    src/app/MainWindow.h
    src/app/MainWindow.cpp
    src/widgets/SvgIconHelper.h
    src/widgets/SvgIconHelper.cpp
    src/widgets/StatusBadge.h
    src/widgets/StatusBadge.cpp
    src/widgets/PinoutDiagramWidget.h
    src/widgets/PinoutDiagramWidget.cpp
    src/modules/dap/DapSidecarClient.h
    src/modules/dap/DapSidecarClient.cpp
    src/modules/dap/DapFirmwareMerger.h
    src/modules/dap/DapFirmwareMerger.cpp
    src/modules/dap/DapToolsDialogs.h
    src/modules/dap/DapToolsDialogs.cpp
    src/modules/dap/DapPage.h
    src/modules/dap/DapPage.cpp
    src/modules/flash/ChipDatabase.h
    src/modules/flash/ChipDatabase.cpp
    src/modules/flash/HexDocument.h
    src/modules/flash/HexDocument.cpp
    src/modules/flash/HexEditorWidget.h
    src/modules/flash/HexEditorWidget.cpp
    src/modules/flash/FlashPage.h
    src/modules/flash/FlashPage.cpp
    src/modules/flash/BusDebugDialog.h
    src/modules/flash/BusDebugDialog.cpp
    src/modules/flash/FlashToolsDialogs.h
    src/modules/flash/FlashToolsDialogs.cpp
    src/modules/serial/SerialTypes.h
    src/modules/serial/SerialProtocolHelpers.h
    src/modules/serial/SerialProtocolHelpers.cpp
    src/modules/serial/SerialController.h
    src/modules/serial/SerialController.cpp
    src/modules/serial/SerialLogBuffer.h
    src/modules/serial/SerialLogBuffer.cpp
    src/modules/serial/PrintfLogView.h
    src/modules/serial/PrintfLogView.cpp
    src/modules/serial/Vt100Screen.h
    src/modules/serial/Vt100Screen.cpp
    src/modules/serial/Vt100TerminalWidget.h
    src/modules/serial/Vt100TerminalWidget.cpp
    src/modules/serial/SerialWaveformWidget.h
    src/modules/serial/SerialWaveformWidget.cpp
    src/modules/serial/SerialFileTransferDialog.h
    src/modules/serial/SerialFileTransferDialog.cpp
    src/modules/serial/SerialPanel.h
    src/modules/serial/SerialPanel.cpp
    src/modules/upgrade/GithubReleaseClient.h
    src/modules/upgrade/GithubReleaseClient.cpp
    src/modules/upgrade/AppSelfUpdater.h
    src/modules/upgrade/AppSelfUpdater.cpp
    src/modules/upgrade/UpgradePage.h
    src/modules/upgrade/UpgradePage.cpp
    src/modules/settings/Win7DriverInstaller.h
    src/modules/settings/Win7DriverInstaller.cpp
    src/modules/settings/SettingsPage.h
    src/modules/settings/SettingsPage.cpp
    src/modules/isd2360/Isd2360Codec.h
    src/modules/isd2360/Isd2360Codec.cpp
    src/modules/isd2360/Isd2360Image.h
    src/modules/isd2360/Isd2360Image.cpp
    src/modules/isd2360/Isd2360Page.h
    src/modules/isd2360/Isd2360Page.cpp
    resources/resources.qrc
)

set(CHERRYLINK_TS_FILES
    resources/translations/cherrylink_zh_CN.ts
    resources/translations/cherrylink_en_US.ts
)

set(CHERRYLINK_WIN_RESOURCES "")
if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/cherrylink.rc")
    set(CHERRYLINK_WIN_RESOURCES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/cherrylink.rc")
endif()

if(WIN32)
    add_executable(${PROJECT_NAME} WIN32 ${CHERRYLINK_SOURCES} ${CHERRYLINK_WIN_RESOURCES})
else()
    add_executable(${PROJECT_NAME} ${CHERRYLINK_SOURCES})
endif()

target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    CHERRYLINK_APP_VERSION="${PROJECT_VERSION}"
    CHERRYLINK_HAS_QWINDOWKIT=${CHERRYLINK_HAS_QWINDOWKIT}
)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /utf-8 /Zc:__cplusplus)
else()
    target_compile_options(${PROJECT_NAME} PRIVATE -Wall -Wextra -Wpedantic)
endif()

target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Gui
    Qt${QT_VERSION_MAJOR}::Widgets
    Qt${QT_VERSION_MAJOR}::Svg
    Qt${QT_VERSION_MAJOR}::SerialPort
    Qt${QT_VERSION_MAJOR}::Network
)

if(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE shell32 setupapi cfgmgr32 advapi32 winmm)
endif()

if(CHERRYLINK_HAS_QWINDOWKIT)
    target_link_libraries(${PROJECT_NAME} PRIVATE QWindowKit::Widgets)
endif()

if(TARGET PkgConfig::LIBUSB)
    target_link_libraries(${PROJECT_NAME} PRIVATE PkgConfig::LIBUSB)
else()
    target_include_directories(${PROJECT_NAME} PRIVATE "${LIBUSB_INCLUDE_DIR}")
    target_link_libraries(${PROJECT_NAME} PRIVATE "${LIBUSB_LIBRARY}")
endif()

# Compile .ts -> .qm and copy runtime assets to output directory
if(TARGET Qt${QT_VERSION_MAJOR}::lrelease)
    set(CHERRYLINK_QM_DIR "${CMAKE_CURRENT_BINARY_DIR}/translations")
    file(MAKE_DIRECTORY "${CHERRYLINK_QM_DIR}")
    set(CHERRYLINK_QM_FILES "")
    foreach(_ts_file IN LISTS CHERRYLINK_TS_FILES)
        get_filename_component(_ts_name "${_ts_file}" NAME_WE)
        set(_qm_file "${CHERRYLINK_QM_DIR}/${_ts_name}.qm")
        add_custom_command(
            OUTPUT "${_qm_file}"
            COMMAND "$<TARGET_FILE:Qt${QT_VERSION_MAJOR}::lrelease>" "${CMAKE_CURRENT_SOURCE_DIR}/${_ts_file}" -qm "${_qm_file}"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${_ts_file}"
            COMMENT "Compiling translation ${_ts_file} -> ${_ts_name}.qm"
            VERBATIM
        )
        list(APPEND CHERRYLINK_QM_FILES "${_qm_file}")
    endforeach()
    add_custom_target(CherryLinkTranslations ALL DEPENDS ${CHERRYLINK_QM_FILES})
    add_dependencies(${PROJECT_NAME} CherryLinkTranslations)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${PROJECT_NAME}>/translations"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${CHERRYLINK_QM_FILES} "$<TARGET_FILE_DIR:${PROJECT_NAME}>/translations/"
        COMMENT "Copying compiled .qm translations to output directory"
        VERBATIM
    )
endif()

add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${PROJECT_NAME}>/db"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/db/chips_db.json"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/db/chips_db.json"
    COMMENT "Copying chips_db.json to output directory"
    VERBATIM
)

add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${PROJECT_NAME}>/drivers/win7"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/win7_drivers/cherrylink_dap_winusb.inf"
        "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/win7_drivers/cherrylink_cdc_usbser.inf"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/drivers/win7/"
    COMMENT "Copying Windows 7 INF driver package to output directory"
    VERBATIM
)

# Hook for Rust dap-sidecar binary deployment (implemented in Stage 6)
set(_sidecar_name "dap-sidecar${CMAKE_EXECUTABLE_SUFFIX}")
set(CHERRYLINK_SIDECAR_BIN "${CMAKE_CURRENT_SOURCE_DIR}/dap-sidecar/target/release/${_sidecar_name}"
    CACHE FILEPATH "Path to prebuilt dap-sidecar binary")
if(EXISTS "${CHERRYLINK_SIDECAR_BIN}")
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${CHERRYLINK_SIDECAR_BIN}" "$<TARGET_FILE_DIR:${PROJECT_NAME}>/${_sidecar_name}"
        COMMENT "Copying dap-sidecar binary to output directory"
        VERBATIM
    )
endif()

if(UNIX AND NOT APPLE)
    install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION .)
    if(EXISTS "${CHERRYLINK_SIDECAR_BIN}")
        install(PROGRAMS "${CHERRYLINK_SIDECAR_BIN}" DESTINATION .)
    endif()
    if(CHERRYLINK_QM_FILES)
        install(FILES ${CHERRYLINK_QM_FILES} DESTINATION translations)
    endif()
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/resources/db/chips_db.json" DESTINATION db)
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/99-cherrylink.rules" DESTINATION share/cherrylink)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/cherrylinkdesktop.desktop")
        install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/packaging/linux/cherrylinkdesktop.desktop" DESTINATION share/cherrylink)
    endif()
    install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/app-logo.svg"
        DESTINATION share/icons/hicolor/scalable/apps
        RENAME cherrylinkdesktop.svg)
endif()

if(CHERRYLINK_BUILD_TESTS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_protocol.cpp")
    enable_testing()
    add_executable(CherryLinkProtocolTests
        tests/test_protocol.cpp
        src/core/AppConfig.h
        src/core/AppConfig.cpp
        src/core/AppLog.h
        src/core/AppLog.cpp
        src/protocol/FirmwareImage.h
        src/protocol/FirmwareImage.cpp
        src/modules/upgrade/AppSelfUpdater.h
        src/modules/upgrade/AppSelfUpdater.cpp
        src/modules/upgrade/GithubReleaseClient.h
        src/modules/upgrade/GithubReleaseClient.cpp
    )
    target_include_directories(CherryLinkProtocolTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(CherryLinkProtocolTests PRIVATE Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Network)
    if(MSVC)
        target_compile_options(CherryLinkProtocolTests PRIVATE /W4 /utf-8 /Zc:__cplusplus)
    else()
        target_compile_options(CherryLinkProtocolTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME CherryLinkProtocolTests COMMAND CherryLinkProtocolTests)

    add_executable(CherryLinkSerialTests
        tests/test_serial.cpp
        src/modules/serial/SerialTypes.h
        src/modules/serial/SerialProtocolHelpers.h
        src/modules/serial/SerialProtocolHelpers.cpp
        src/modules/serial/SerialController.h
        src/modules/serial/SerialController.cpp
        src/modules/serial/SerialLogBuffer.h
        src/modules/serial/SerialLogBuffer.cpp
        src/modules/serial/Vt100Screen.h
        src/modules/serial/Vt100Screen.cpp
    )
    target_include_directories(CherryLinkSerialTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(CherryLinkSerialTests PRIVATE Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::SerialPort)
    if(MSVC)
        target_compile_options(CherryLinkSerialTests PRIVATE /W4 /utf-8 /Zc:__cplusplus)
    else()
        target_compile_options(CherryLinkSerialTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME CherryLinkSerialTests COMMAND CherryLinkSerialTests)

    add_executable(CherryLinkFlashTests
        tests/test_flash.cpp
        src/modules/flash/ChipDatabase.h
        src/modules/flash/ChipDatabase.cpp
        src/modules/flash/HexDocument.h
        src/modules/flash/HexDocument.cpp
        src/protocol/ProgrammerProtocol.h
        src/protocol/ProgrammerProtocol.cpp
        src/transport/UsbDeviceInfo.h
        src/transport/UsbBulkTransport.h
        src/transport/UsbBulkTransport.cpp
    )
    target_include_directories(CherryLinkFlashTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(CherryLinkFlashTests PRIVATE Qt${QT_VERSION_MAJOR}::Core)
    if(TARGET PkgConfig::LIBUSB)
        target_link_libraries(CherryLinkFlashTests PRIVATE PkgConfig::LIBUSB)
    else()
        target_include_directories(CherryLinkFlashTests PRIVATE "${LIBUSB_INCLUDE_DIR}")
        target_link_libraries(CherryLinkFlashTests PRIVATE "${LIBUSB_LIBRARY}")
    endif()
    if(WIN32)
        target_link_libraries(CherryLinkFlashTests PRIVATE setupapi cfgmgr32 advapi32)
    endif()
    if(MSVC)
        target_compile_options(CherryLinkFlashTests PRIVATE /W4 /utf-8 /Zc:__cplusplus)
    else()
        target_compile_options(CherryLinkFlashTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME CherryLinkFlashTests COMMAND CherryLinkFlashTests)

    add_executable(CherryLinkDapTests
        tests/test_dap.cpp
        src/core/AppConfig.h
        src/core/AppConfig.cpp
        src/core/AppLog.h
        src/core/AppLog.cpp
        src/modules/dap/DapFirmwareMerger.h
        src/modules/dap/DapFirmwareMerger.cpp
        src/modules/dap/DapSidecarClient.h
        src/modules/dap/DapSidecarClient.cpp
    )
    target_include_directories(CherryLinkDapTests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(CherryLinkDapTests PRIVATE Qt${QT_VERSION_MAJOR}::Core)
    if(MSVC)
        target_compile_options(CherryLinkDapTests PRIVATE /W4 /utf-8 /Zc:__cplusplus)
    else()
        target_compile_options(CherryLinkDapTests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME CherryLinkDapTests COMMAND CherryLinkDapTests)

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_devicemanager.cpp")
        add_executable(CherryLinkDeviceManagerTests
            tests/test_devicemanager.cpp
            src/core/DeviceManager.h
            src/core/DeviceManager.cpp
            src/core/AppLog.h
            src/core/AppLog.cpp
            src/protocol/BootloaderProtocol.h
            src/protocol/BootloaderProtocol.cpp
            src/protocol/DapProtocol.h
            src/protocol/DapProtocol.cpp
            src/protocol/FirmwareImage.h
            src/protocol/FirmwareImage.cpp
            src/protocol/ProgrammerProtocol.h
            src/protocol/ProgrammerProtocol.cpp
            src/modules/flash/ChipDatabase.h
            src/modules/flash/ChipDatabase.cpp
            src/transport/UsbDeviceInfo.h
            src/transport/UsbBulkTransport.h
            src/transport/UsbBulkTransport.cpp
        )
        target_include_directories(CherryLinkDeviceManagerTests PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
        )
        target_link_libraries(CherryLinkDeviceManagerTests PRIVATE Qt${QT_VERSION_MAJOR}::Core)
        if(TARGET PkgConfig::LIBUSB)
            target_link_libraries(CherryLinkDeviceManagerTests PRIVATE PkgConfig::LIBUSB)
        else()
            target_include_directories(CherryLinkDeviceManagerTests PRIVATE "${LIBUSB_INCLUDE_DIR}")
            target_link_libraries(CherryLinkDeviceManagerTests PRIVATE "${LIBUSB_LIBRARY}")
        endif()
        if(WIN32)
            target_link_libraries(CherryLinkDeviceManagerTests PRIVATE setupapi cfgmgr32 advapi32)
        endif()
        if(MSVC)
            target_compile_options(CherryLinkDeviceManagerTests PRIVATE /W4 /utf-8 /Zc:__cplusplus)
        else()
            target_compile_options(CherryLinkDeviceManagerTests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME CherryLinkDeviceManagerTests COMMAND CherryLinkDeviceManagerTests)
    endif()

    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_isd2360.cpp")
        add_executable(CherryLinkIsd2360Tests
            tests/test_isd2360.cpp
            src/modules/isd2360/Isd2360Codec.h
            src/modules/isd2360/Isd2360Codec.cpp
            src/modules/isd2360/Isd2360Image.h
            src/modules/isd2360/Isd2360Image.cpp
            src/protocol/ProgrammerProtocol.h
            src/protocol/ProgrammerProtocol.cpp
            src/transport/UsbDeviceInfo.h
            src/transport/UsbBulkTransport.h
            src/transport/UsbBulkTransport.cpp
        )
        target_include_directories(CherryLinkIsd2360Tests PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
        )
        target_link_libraries(CherryLinkIsd2360Tests PRIVATE Qt${QT_VERSION_MAJOR}::Core)
        if(TARGET PkgConfig::LIBUSB)
            target_link_libraries(CherryLinkIsd2360Tests PRIVATE PkgConfig::LIBUSB)
        else()
            target_include_directories(CherryLinkIsd2360Tests PRIVATE "${LIBUSB_INCLUDE_DIR}")
            target_link_libraries(CherryLinkIsd2360Tests PRIVATE "${LIBUSB_LIBRARY}")
        endif()
        if(WIN32)
            target_link_libraries(CherryLinkIsd2360Tests PRIVATE setupapi cfgmgr32 advapi32)
        endif()
        if(MSVC)
            target_compile_options(CherryLinkIsd2360Tests PRIVATE /W4 /utf-8 /Zc:__cplusplus)
        else()
            target_compile_options(CherryLinkIsd2360Tests PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME CherryLinkIsd2360Tests COMMAND CherryLinkIsd2360Tests)
    endif()
endif()
