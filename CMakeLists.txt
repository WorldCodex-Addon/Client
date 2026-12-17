cmake_minimum_required(VERSION 3.21)

# Release builds pass the tag's version (v1.2.3 -> 1.2.3); see .github/workflows/release.yml.
set(WCX_RELEASE_VERSION "1.0.0" CACHE STRING "Version of the app (major.minor.patch)")
# The full tag (v1.2.0-beta.1), so the updater knows a pre-release from the release itself. Empty: WCX_RELEASE_VERSION.
set(WCX_RELEASE_TAG "" CACHE STRING "Release tag this build is made from")
project(WorldCodexApp VERSION ${WCX_RELEASE_VERSION} LANGUAGES C CXX)

# Updates come from the GitHub releases of this repository. Only releases whose SHA256SUMS is signed
# with the Ed25519 key in packaging/update-signing-key.pub are installed (see README, "Releases").
set(WCX_UPDATE_REPO "WorldCodex-Addon/Client" CACHE STRING "GitHub repository to look for updates in (owner/name)")
set(_wcx_update_key "")
if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/update-signing-key.pub)
    file(READ ${CMAKE_CURRENT_SOURCE_DIR}/packaging/update-signing-key.pub _wcx_update_key)
    string(STRIP "${_wcx_update_key}" _wcx_update_key)
endif ()
set(WCX_UPDATE_PUBLIC_KEY "${_wcx_update_key}" CACHE STRING "Base64 Ed25519 public key for update signatures")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# compile_commands.json: clang-tidy, clazy, cppcheck and IDEs read the build flags from it
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(WCX_BUILD_TESTS "Build the unit tests" ON)
option(WCX_BUILD_APP "Build the desktop application" ON)

# Qt 6.8 is the current LTS line; anything newer works as well.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Network Sql Concurrent OPTIONAL_COMPONENTS Svg)
qt_standard_project_setup(REQUIRES 6.8)
set(CMAKE_AUTORCC ON) # compiles resources/resources.qrc (icons, fonts); not part of the standard setup

if (MSVC)
    set(WCX_WARNINGS /W4 /permissive- /utf-8 /Zc:__cplusplus)
else ()
    set(WCX_WARNINGS -Wall -Wextra -Wpedantic)
endif ()

include(FetchContent)
# Fetched dependencies are built, but not installed with the app (CMake 3.28+).
set(WCX_FETCH_EXCLUDE)
if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
    set(WCX_FETCH_EXCLUDE EXCLUDE_FROM_ALL)
endif ()

# zlib (raw DEFLATE for share strings): from the system on Linux and macOS, built from source
# where there is none (Windows).
find_package(ZLIB QUIET)
if (NOT ZLIB_FOUND)
    message(STATUS "zlib not found, building it from source")
    set(SKIP_INSTALL_ALL ON)
    set(ZLIB_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE) # its example tests would land in ctest
    FetchContent_Declare(zlib
            URL https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz
            URL_HASH SHA256=9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23
            ${WCX_FETCH_EXCLUDE})
    FetchContent_MakeAvailable(zlib)
    # zlib's own CMake sets no usage requirements
    target_include_directories(zlibstatic INTERFACE ${zlib_SOURCE_DIR} ${zlib_BINARY_DIR})
    add_library(ZLIB::ZLIB ALIAS zlibstatic)
endif ()

# The API token goes into the OS credential store (Secret Service / KWallet, macOS Keychain,
# Windows Credential Manager) through QtKeychain. Use the system package when there is one.
find_package(Qt6Keychain QUIET)
if (Qt6Keychain_FOUND)
    set(WCX_KEYCHAIN_TARGET Qt6Keychain::Qt6Keychain)
else ()
    message(STATUS "Qt6Keychain not found, building QtKeychain from source")
    set(BUILD_WITH_QT5 OFF CACHE BOOL "" FORCE) # Qt 6 is the default since QtKeychain 0.17
    # Since 0.17, Windows entries carry the service name; this keeps reading the tokens that
    # earlier builds (QtKeychain 0.15) stored, so users need not sign in again.
    set(USE_COMPAT_NAMING_SCHEME ON CACHE BOOL "" FORCE)
    set(BUILD_TRANSLATIONS OFF CACHE BOOL "" FORCE)
    set(BUILD_TEST_APPLICATION OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTING_SAVED ${BUILD_TESTING})
    set(BUILD_TESTING OFF) # keep QtKeychain's own tests out of ctest
    if (UNIX AND NOT APPLE)
        # Secret Service (GNOME Keyring, KeePassXC, ...) needs libsecret; without it only KWallet works.
        find_package(PkgConfig QUIET)
        if (PkgConfig_FOUND)
            pkg_check_modules(LIBSECRET QUIET libsecret-1)
        endif ()
        if (NOT LIBSECRET_FOUND)
            message(WARNING "libsecret not found: the API token can only be stored in KWallet. "
                    "Install libsecret-devel / libsecret-1-dev, or better the qtkeychain-qt6 package.")
        endif ()
        set(LIBSECRET_SUPPORT ${LIBSECRET_FOUND} CACHE BOOL "" FORCE)
    endif ()
    set(BUILD_SHARED_LIBS_SAVED ${BUILD_SHARED_LIBS})
    set(BUILD_SHARED_LIBS OFF) # linked into the app: nothing extra to ship
    FetchContent_Declare(qtkeychain
            GIT_REPOSITORY https://github.com/frankosterfeld/qtkeychain.git
            GIT_TAG 0.18.0
            ${WCX_FETCH_EXCLUDE})
    FetchContent_MakeAvailable(qtkeychain)
    set(BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS_SAVED})
    set(BUILD_TESTING ${BUILD_TESTING_SAVED})
    set(WCX_KEYCHAIN_TARGET qt6keychain)
    # static: its export header must not declare the functions as DLL imports (Windows)
    target_compile_definitions(qt6keychain PUBLIC QT6KEYCHAIN_STATIC_DEFINE)
endif ()

# Monocypher: Ed25519 signature check of updates (BSD-2-Clause or CC0)
FetchContent_Declare(monocypher
        URL https://github.com/LoupVaillant/Monocypher/archive/refs/tags/4.0.3.tar.gz
        URL_HASH SHA256=a7cbae546fbdc489bca632c3747e1ceb8ca3d4bd39e2706a0916f28ccd280e50
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        ${WCX_FETCH_EXCLUDE})
FetchContent_MakeAvailable(monocypher)
add_library(wcx_monocypher STATIC
        ${monocypher_SOURCE_DIR}/src/monocypher.c
        ${monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c)
target_include_directories(wcx_monocypher SYSTEM PUBLIC
        ${monocypher_SOURCE_DIR}/src ${monocypher_SOURCE_DIR}/src/optional)

# Everything except the UI: parsing, share strings, API, catalog. Shared by the app and the tests.
add_library(wcx_core STATIC
        src/core/LuaValue.cpp src/core/LuaValue.h
        src/core/SavedVariables.cpp src/core/SavedVariables.h
        src/core/ShareString.cpp src/core/ShareString.h
        src/core/ApiClient.cpp src/core/ApiClient.h
        src/core/TokenStore.cpp src/core/TokenStore.h
        src/core/Settings.cpp src/core/Settings.h
        src/core/Catalog.cpp src/core/Catalog.h
        src/core/GameData.cpp src/core/GameData.h
        src/core/SearchSchema.cpp src/core/SearchSchema.h
        src/core/UpdateSupport.cpp src/core/UpdateSupport.h
        src/core/Updater.cpp src/core/Updater.h
        src/sync/SyncManager.cpp src/sync/SyncManager.h
)
target_include_directories(wcx_core PUBLIC src)
target_compile_options(wcx_core PRIVATE ${WCX_WARNINGS})
target_link_libraries(wcx_core PUBLIC
        Qt6::Core Qt6::Gui Qt6::Network Qt6::Sql Qt6::Concurrent ZLIB::ZLIB ${WCX_KEYCHAIN_TARGET})
target_link_libraries(wcx_core PRIVATE wcx_monocypher)
target_compile_definitions(wcx_core PUBLIC
        WCX_VERSION="${PROJECT_VERSION}"
        WCX_VERSION_TAG="${WCX_RELEASE_TAG}"
        WCX_UPDATE_REPO="${WCX_UPDATE_REPO}"
        WCX_UPDATE_PUBLIC_KEY="${WCX_UPDATE_PUBLIC_KEY}")

if (WCX_BUILD_APP)
    qt_add_executable(WorldCodexApp WIN32 MACOSX_BUNDLE
            src/main.cpp
            src/ui/MainWindow.cpp src/ui/MainWindow.h
            src/ui/SyncPage.cpp src/ui/SyncPage.h
            src/ui/BrowserPage.cpp src/ui/BrowserPage.h
            src/ui/SearchForm.cpp src/ui/SearchForm.h
            src/ui/ResultsModel.cpp src/ui/ResultsModel.h
            src/ui/DetailView.cpp src/ui/DetailView.h
            src/ui/DetailRenderer.cpp src/ui/DetailRenderer.h
            src/ui/SpawnMap.cpp src/ui/SpawnMap.h
            src/ui/SettingsDialog.cpp src/ui/SettingsDialog.h
            src/ui/UpdateDialog.cpp src/ui/UpdateDialog.h
            src/ui/Style.cpp src/ui/Style.h
            src/ui/Chrome.cpp src/ui/Chrome.h
            resources/resources.qrc
    )
    target_link_libraries(WorldCodexApp PRIVATE wcx_core Qt6::Widgets)
    target_compile_options(WorldCodexApp PRIVATE ${WCX_WARNINGS})
    # The icons are SVG. Linking Qt Svg makes the deploy step ship its image plugins.
    if (TARGET Qt6::Svg)
        target_link_libraries(WorldCodexApp PRIVATE Qt6::Svg)
    else ()
        message(WARNING "Qt6 Svg not found: icons need the Qt SVG plugin at runtime (install qt6-qtsvg / qt6-svg-dev)")
    endif ()

    # WorldCodex.exe / WorldCodex.app; worldcodex-app on Linux (desktop file, AppImage)
    if (WIN32 OR APPLE)
        set(WCX_OUTPUT_NAME WorldCodex)
    else ()
        set(WCX_OUTPUT_NAME worldcodex-app)
    endif ()
    set_target_properties(WorldCodexApp PROPERTIES
            OUTPUT_NAME ${WCX_OUTPUT_NAME}
            MACOSX_BUNDLE_BUNDLE_NAME "WorldCodex"
            MACOSX_BUNDLE_GUI_IDENTIFIER "net.worldcodex.App"
            MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
            MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
            MACOSX_BUNDLE_COPYRIGHT "WorldCodex")
    if (WIN32)
        target_sources(WorldCodexApp PRIVATE resources/worldcodex.rc) # exe icon
    endif ()
    if (APPLE)
        set_source_files_properties(resources/worldcodex.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        target_sources(WorldCodexApp PRIVATE resources/worldcodex.icns)
        set_target_properties(WorldCodexApp PROPERTIES MACOSX_BUNDLE_ICON_FILE worldcodex.icns)
    endif ()
endif ()

if (WCX_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(wcx_tests tests/tst_core.cpp)
    target_link_libraries(wcx_tests PRIVATE wcx_core Qt6::Test)
    target_compile_options(wcx_tests PRIVATE ${WCX_WARNINGS})
    target_compile_definitions(wcx_tests PRIVATE WCX_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME wcx_tests COMMAND wcx_tests)
endif ()

if (WCX_BUILD_APP)
    if (WIN32)
        # portable folder: WorldCodex.exe and its DLLs at the top, Qt plugins in subfolders
        set(CMAKE_INSTALL_BINDIR "." CACHE STRING "")
    endif ()
    include(GNUInstallDirs)
    install(TARGETS WorldCodexApp RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)
    # Windows and macOS: after the app is installed, copy Qt and its plugins next to it
    # (windeployqt / macdeployqt), so the folder or bundle runs on machines without Qt.
    if (WIN32 OR APPLE)
        qt_generate_deploy_app_script(TARGET WorldCodexApp OUTPUT_SCRIPT wcx_deploy_script NO_TRANSLATIONS)
        install(SCRIPT ${wcx_deploy_script})
    endif ()
    if (WIN32)
        # the MSVC runtime, so no separate Visual C++ redistributable is needed
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION ${CMAKE_INSTALL_BINDIR})
        include(InstallRequiredSystemLibraries)
    endif ()
    if (UNIX AND NOT APPLE)
        install(FILES packaging/net.worldcodex.App.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
        install(FILES resources/icons/worldcodex.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
                RENAME net.worldcodex.App.svg)
    endif ()
endif ()

# clang-format, clang-tidy, clazy, cppcheck, sanitizers: see cmake/CodeQuality.cmake
include(cmake/CodeQuality.cmake)
