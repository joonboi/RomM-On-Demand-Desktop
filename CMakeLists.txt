cmake_minimum_required(VERSION 3.20)

project(RomMOnDemandDesktop
    VERSION 1.2.0
    LANGUAGES C CXX
)

option(ROMM_DESKTOP_PRODUCTION
    "Build the production desktop application" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS
    Widgets
    Svg
    Concurrent
    Network
)

find_package(RomM CONFIG REQUIRED)
if(RomM_VERSION VERSION_LESS 1.0.0)
    message(FATAL_ERROR "RomM engine SDK 1.0.0 or newer is required")
endif()
add_library(romm-api-headers INTERFACE)
target_include_directories(romm-api-headers INTERFACE $<TARGET_PROPERTY:RomM::romm,INTERFACE_INCLUDE_DIRECTORIES>)

# The maintenance helper embeds separate release trust anchors. Raw signed
# development fixtures continue to use an explicitly configured test key.
set(ROMM_UPDATE_PUBLIC_KEY_HEX "" CACHE STRING "Trusted engine Ed25519 public key (32 bytes, hex)")
set(ROMM_DESKTOP_UPDATE_PUBLIC_KEY_HEX "" CACHE STRING "Trusted desktop Ed25519 public key (32 bytes, hex)")
foreach(ROMM_KEY ROMM_UPDATE_PUBLIC_KEY_HEX ROMM_DESKTOP_UPDATE_PUBLIC_KEY_HEX)
    if(ROMM_DESKTOP_PRODUCTION OR NOT "${${ROMM_KEY}}" STREQUAL "")
        string(LENGTH "${${ROMM_KEY}}" ROMM_UPDATE_KEY_LENGTH)
        if(NOT ROMM_UPDATE_KEY_LENGTH EQUAL 64 OR
           NOT "${${ROMM_KEY}}" MATCHES "^[0-9a-fA-F]+$" OR
           "${${ROMM_KEY}}" MATCHES "^0+$")
            message(FATAL_ERROR "${ROMM_KEY} must be a configured Ed25519 update public key")
        endif()
    endif()
endforeach()
find_package(LibArchive QUIET)
find_package(ZLIB REQUIRED)
if(NOT LibArchive_FOUND)
    if(ROMM_DESKTOP_PRODUCTION OR NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "Libarchive development files are required")
    endif()
    find_library(ROMM_LIBARCHIVE_RUNTIME NAMES libarchive.so.13 REQUIRED)
    add_library(LibArchive::LibArchive UNKNOWN IMPORTED)
    set_target_properties(LibArchive::LibArchive PROPERTIES IMPORTED_LOCATION "${ROMM_LIBARCHIVE_RUNTIME}")
endif()

find_package(OpenSSL REQUIRED COMPONENTS Crypto)
if(APPLE AND ROMM_DESKTOP_PRODUCTION)
    set(ROMM_MACOS_SIGNING_MODE "DEVELOPER_ID" CACHE STRING "macOS production signing policy")
    set_property(CACHE ROMM_MACOS_SIGNING_MODE PROPERTY STRINGS ADHOC DEVELOPER_ID)
    set(ROMM_MACOS_TEAM_ID "" CACHE STRING "Developer ID team identifier")

    if(ROMM_MACOS_SIGNING_MODE STREQUAL "DEVELOPER_ID")
        string(LENGTH "${ROMM_MACOS_TEAM_ID}" ROMM_TEAM_ID_LENGTH)
        if(NOT ROMM_TEAM_ID_LENGTH EQUAL 10 OR NOT ROMM_MACOS_TEAM_ID MATCHES "^[A-Z0-9]+$")
            message(FATAL_ERROR "Production Developer ID mode requires the team identifier")
        endif()
        add_compile_definitions(ROMM_MACOS_ADHOC=0
                                ROMM_MACOS_TEAM_ID="${ROMM_MACOS_TEAM_ID}")
    elseif(ROMM_MACOS_SIGNING_MODE STREQUAL "ADHOC")
        add_compile_definitions(ROMM_MACOS_ADHOC=1)
    else()
        message(FATAL_ERROR "Unsupported macOS production signing mode")
    endif()

    message(STATUS "macOS production signing: ${ROMM_MACOS_SIGNING_MODE}")
    add_compile_definitions(
        ROMM_UPDATE_PUBLIC_KEY_HEX="${ROMM_UPDATE_PUBLIC_KEY_HEX}")
endif()

add_executable(romm-on-demand-desktop
    src/main.cpp
    src/update/UpdateChecker.hpp
    src/application/ApplicationController.hpp
    src/application/ApplicationController.cpp
    src/tray/TrayController.hpp
    src/tray/TrayController.cpp
    src/engine/EngineClient.hpp
    src/engine/EngineClient.cpp
    src/gui/LoginDialog.hpp
    src/gui/LoginDialog.cpp
    src/gui/SettingsDialog.hpp
    src/gui/SettingsDialog.cpp
    src/platform/VirtualFilesystem.hpp
    src/platform/StartupIntegration.hpp
    assets/resources.qrc
)

target_link_libraries(romm-on-demand-desktop PRIVATE
    Qt6::Widgets
    Qt6::Svg
    Qt6::Concurrent
    Qt6::Network
    romm-api-headers
)

set(ROMM_DESKTOP_BUILD_VERSION "${PROJECT_VERSION}")
set(ROMM_TEST_DESKTOP_VERSION "" CACHE STRING "Development-only desktop version fixture")
if(NOT ROMM_TEST_DESKTOP_VERSION STREQUAL "")
    if(ROMM_DESKTOP_PRODUCTION OR NOT ROMM_TEST_DESKTOP_VERSION MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$")
        message(FATAL_ERROR "Desktop fixture version is only valid for a development build")
    endif()
    set(ROMM_DESKTOP_BUILD_VERSION "${ROMM_TEST_DESKTOP_VERSION}")
endif()

target_compile_definitions(romm-on-demand-desktop PRIVATE
    ROMM_DESKTOP_VERSION="${ROMM_DESKTOP_BUILD_VERSION}"
    ROMM_DESKTOP_PRODUCTION=$<BOOL:${ROMM_DESKTOP_PRODUCTION}>
)

if(WIN32)
    add_subdirectory(platforms/windows)
    set_target_properties(romm-on-demand-desktop PROPERTIES
        WIN32_EXECUTABLE TRUE
    )
elseif(APPLE)
    enable_language(OBJCXX)
    add_subdirectory(platforms/macos)
    find_program(ROMM_ICONUTIL iconutil REQUIRED)
    add_executable(romm-generate-icon platforms/macos/GenerateIcon.cpp)
    target_link_libraries(romm-generate-icon PRIVATE Qt6::Gui Qt6::Svg)
    # The generator runs on the build host, including during cross-builds.
    execute_process(COMMAND uname -m OUTPUT_VARIABLE ROMM_HOST_ARCH OUTPUT_STRIP_TRAILING_WHITESPACE)
    set_target_properties(romm-generate-icon PROPERTIES OSX_ARCHITECTURES "${ROMM_HOST_ARCH}")
    set(ROMM_ICONSET "${CMAKE_CURRENT_BINARY_DIR}/RomM.iconset")
    set(ROMM_ICNS "${CMAKE_CURRENT_BINARY_DIR}/RomM.icns")
    add_custom_command(
        OUTPUT "${ROMM_ICNS}"
        COMMAND $<TARGET_FILE:romm-generate-icon>
            "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/connected.svg" "${ROMM_ICONSET}"
        COMMAND "${ROMM_ICONUTIL}" -c icns "${ROMM_ICONSET}" -o "${ROMM_ICNS}"
        DEPENDS romm-generate-icon assets/icons/connected.svg platforms/macos/GenerateIcon.cpp
        VERBATIM
    )
    set_source_files_properties("${ROMM_ICNS}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(romm-on-demand-desktop PRIVATE "${ROMM_ICNS}")
    set_target_properties(romm-on-demand-desktop PROPERTIES
        MACOSX_BUNDLE_ICON_FILE RomM.icns
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "RomM-On-Demand Desktop"
        MACOSX_BUNDLE_GUI_IDENTIFIER "app.romm.ondemand.desktop"
    )
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_subdirectory(platforms/linux)

    include(GNUInstallDirs)

    install(TARGETS romm-on-demand-desktop
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )

    install(
        FILES packaging/linux/romm-on-demand-desktop.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
    )

    install(
        FILES assets/icons/connected.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
        RENAME romm-on-demand-desktop.svg
    )
else()
    message(FATAL_ERROR "Unsupported desktop platform")
endif()

if(APPLE AND ROMM_DESKTOP_PRODUCTION)
    target_link_libraries(romm-desktop-platform PRIVATE OpenSSL::Crypto)
    target_link_libraries(romm-on-demand-desktop PRIVATE OpenSSL::Crypto)
endif()

add_executable(romm-engine-maintenance src/update/MaintenanceMain.cpp src/update/PackageDownload.hpp)
if(WIN32)
    target_compile_definitions(romm-engine-maintenance PRIVATE NOMINMAX)
    target_link_libraries(romm-engine-maintenance PRIVATE bcrypt)
endif()
target_compile_definitions(romm-engine-maintenance PRIVATE
    ROMM_DESKTOP_PRODUCTION=$<BOOL:${ROMM_DESKTOP_PRODUCTION}>
    ROMM_UPDATE_PUBLIC_KEY_HEX="${ROMM_UPDATE_PUBLIC_KEY_HEX}"
    ROMM_DESKTOP_UPDATE_PUBLIC_KEY_HEX="${ROMM_DESKTOP_UPDATE_PUBLIC_KEY_HEX}")
target_link_libraries(romm-engine-maintenance PRIVATE Qt6::Core Qt6::Network OpenSSL::Crypto LibArchive::LibArchive ZLIB::ZLIB romm-api-headers)
if(WIN32)
    install(TARGETS romm-engine-maintenance RUNTIME DESTINATION .)
elseif(APPLE)
    install(TARGETS romm-engine-maintenance RUNTIME DESTINATION
        romm-on-demand-desktop.app/Contents/MacOS)
else()
    install(TARGETS romm-engine-maintenance RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

option(ROMM_BUILD_UPDATE_TESTS "Build updater regression tests" OFF)
if(ROMM_BUILD_UPDATE_TESTS)
    enable_testing()
    add_executable(romm-update-metadata-test
        tests/update/metadata_test.cpp
        src/update/UpdateChecker.hpp
        src/update/PackageDownload.hpp
    )
    target_compile_definitions(romm-update-metadata-test PRIVATE ROMM_DESKTOP_PRODUCTION=0)
    target_link_libraries(romm-update-metadata-test PRIVATE Qt6::Core Qt6::Network OpenSSL::Crypto LibArchive::LibArchive ZLIB::ZLIB)
    add_test(NAME update-metadata COMMAND romm-update-metadata-test)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_test(NAME update-archive-regressions COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/update/archive_regression.py"
            "$<TARGET_FILE:romm-engine-maintenance>" "${CMAKE_CURRENT_SOURCE_DIR}/artifacts")
        set_tests_properties(update-archive-regressions PROPERTIES SKIP_RETURN_CODE 77)
        add_executable(romm-update-maintenance-test tests/update/maintenance_main.cpp src/update/PackageDownload.hpp)
        target_compile_definitions(romm-update-maintenance-test PRIVATE ROMM_DESKTOP_PRODUCTION=0)
        target_link_libraries(romm-update-maintenance-test PRIVATE Qt6::Core Qt6::Network OpenSSL::Crypto LibArchive::LibArchive ZLIB::ZLIB)
    endif()
endif()


option(ROMM_BUILD_ENGINE_TESTS
    "Build Desktop runtime engine capability tests" OFF)

if(ROMM_BUILD_ENGINE_TESTS)
    add_executable(romm-desktop-engine-test
        tests/engine/runtime_content_test.cpp)
    target_compile_definitions(romm-desktop-engine-test PRIVATE
        ROMM_DESKTOP_PRODUCTION=0)
    target_link_libraries(romm-desktop-engine-test PRIVATE
        Qt6::Core romm-api-headers)
endif()


if(ROMM_BUILD_ENGINE_TESTS)
    add_executable(romm-desktop-production-engine-test
        tests/engine/runtime_content_test.cpp)
    target_compile_definitions(romm-desktop-production-engine-test PRIVATE
        ROMM_DESKTOP_PRODUCTION=1)
    target_link_libraries(romm-desktop-production-engine-test PRIVATE
        Qt6::Core romm-api-headers)
endif()


if(ROMM_BUILD_ENGINE_TESTS)
    find_package(nlohmann_json CONFIG REQUIRED)
    add_executable(romm-desktop-content-path-test
        tests/engine/content_paths_test.cpp)
    target_link_libraries(romm-desktop-content-path-test PRIVATE
        nlohmann_json::nlohmann_json)
endif()
