# Copyright (C) 2026 Jörg Kunze
# SPDX-License-Identifier: GPL-3.0-or-later
#
# This file is part of Mesharet.
#
# Mesharet is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# Mesharet is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.

cmake_minimum_required(VERSION 3.25)

project(
    mesharet
    VERSION 0.3.2
    LANGUAGES CXX
)

# Enforce C++23 across all targets and export compile_commands.json for clangd/clang-tidy
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Require GCC 14+ on Linux/WSL for complete C++23 <print> and <expected> support
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    if(CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14.0)
        message(FATAL_ERROR "mesharet requires GCC 14 or newer (detected GCC ${CMAKE_CXX_COMPILER_VERSION}).")
    endif()
endif()

option(mesharetBuildTests "Build mesharet unit tests" ON)

# ------------------------------------------------------------------------------
# External header-only dependencies (pinned release versions via FetchContent,
# stored strictly inside the out-of-source build directory under _deps/)
# ------------------------------------------------------------------------------
include(FetchContent)

set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
FetchContent_Declare(
    nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

FetchContent_Declare(
    miniaudio
    URL https://github.com/mackron/miniaudio/archive/refs/tags/0.11.26.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(miniaudio)

add_library(mesharetMiniaudio INTERFACE)
target_include_directories(mesharetMiniaudio SYSTEM INTERFACE "${miniaudio_SOURCE_DIR}")

# Collect Git commit hash and UTC build timestamp for versionInfo.hpp
find_package(Git QUIET)
set(mesharetGitCommit "unknown")
if(GIT_FOUND)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short HEAD
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        OUTPUT_VARIABLE mesharetGitCommitRaw
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
        RESULT_VARIABLE mesharetGitResult
    )
    if(mesharetGitResult EQUAL 0 AND NOT mesharetGitCommitRaw STREQUAL "")
        set(mesharetGitCommit "${mesharetGitCommitRaw}")
    endif()
endif()
string(TIMESTAMP mesharetBuildTimestamp "%Y-%m-%dT%H:%M:%SZ" UTC)

# Generate versionInfo.hpp strictly inside the external build directory
configure_file(
    "${CMAKE_SOURCE_DIR}/src/core/versionInfo.hpp.in"
    "${CMAKE_BINARY_DIR}/generated/core/versionInfo.hpp"
    @ONLY
)

# Embed human-readable Markdown system prompts (src/prompts/*.md) into a generated header
# inside the external build directory so binaries remain self-contained and rebuild
# automatically whenever any prompt Markdown file changes.
set(mesharetEmbeddedPromptsHeader "${CMAKE_BINARY_DIR}/generated/core/embeddedPrompts.hpp")
set(mesharetPromptFiles
    "${CMAKE_SOURCE_DIR}/src/prompts/copyEdit.md"
    "${CMAKE_SOURCE_DIR}/src/prompts/editorial.md"
    "${CMAKE_SOURCE_DIR}/src/prompts/commandLine.md"
    "${CMAKE_SOURCE_DIR}/src/prompts/promptify.md"
)
add_custom_command(
    OUTPUT "${mesharetEmbeddedPromptsHeader}"
    COMMAND "${CMAKE_COMMAND}"
        "-DPROMPTS_DIR=${CMAKE_SOURCE_DIR}/src/prompts"
        "-DOUTPUT_HEADER=${mesharetEmbeddedPromptsHeader}"
        -P "${CMAKE_SOURCE_DIR}/buildSystem/cmake/embedPrompts.cmake"
    DEPENDS
        "${CMAKE_SOURCE_DIR}/buildSystem/cmake/embedPrompts.cmake"
        ${mesharetPromptFiles}
    COMMENT "Embedding Markdown system prompts from src/prompts/*.md"
    VERBATIM
)
add_custom_target(mesharetEmbeddedPrompts DEPENDS "${mesharetEmbeddedPromptsHeader}")

# Common compiler options interface
add_library(mesharetWarnings INTERFACE)
if(MSVC)
    target_compile_options(mesharetWarnings INTERFACE /utf-8 /W4)
else()
    target_compile_options(mesharetWarnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# ------------------------------------------------------------------------------
# 1. Core static library (100% platform-independent C++23)
# ------------------------------------------------------------------------------
add_library(mesharetCore STATIC
    src/core/aiConfig.hpp
    src/core/aiConfig.cpp
    src/core/greeting.hpp
    src/core/greeting.cpp
    src/core/httpClient.hpp
    src/core/interactionModel.hpp
    src/core/interactionModel.cpp
    src/core/licenseInfo.hpp
    src/core/licenseInfo.cpp
    src/core/mistralClient.hpp
    src/core/mistralClient.cpp
    src/core/modelCatalog.hpp
    src/core/modelCatalog.cpp
    src/core/promptAmendment.hpp
    src/core/promptAmendment.cpp
    src/core/uiSpec.hpp
    src/core/uiSpec.cpp
    src/core/userConfig.hpp
    src/core/userConfig.cpp
    src/core/vadAudioBuffer.hpp
    src/core/vadAudioBuffer.cpp
    src/core/wavEncoder.hpp
    src/core/wavEncoder.cpp
)
target_include_directories(mesharetCore
    PUBLIC
        "${CMAKE_SOURCE_DIR}/src"
        "${CMAKE_BINARY_DIR}/generated"
)
target_link_libraries(mesharetCore
    PRIVATE
        mesharetWarnings
        nlohmann_json::nlohmann_json
)
add_dependencies(mesharetCore mesharetEmbeddedPrompts)

# ------------------------------------------------------------------------------
# 2. Platform adapter library (OS-specific glue code)
# ------------------------------------------------------------------------------
add_library(mesharetPlatform STATIC
    src/platform/audioCapture.hpp
    src/platform/autostart.hpp
    src/platform/desktopApp.hpp
    src/platform/httpClientFactory.hpp
    src/platform/miniaudioCapture.hpp
    src/platform/miniaudioCapture.cpp
    src/platform/notifier.hpp
    src/platform/consoleNotifier.hpp
    src/platform/consoleNotifier.cpp
)

if(WIN32)
    target_sources(mesharetPlatform PRIVATE
        src/platform/windows/resource.hpp
        src/platform/windows/windowsAutostart.cpp
        src/platform/windows/windowsDesktopApp.hpp
        src/platform/windows/windowsDesktopApp.cpp
        src/platform/windows/windowsHttpClient.hpp
        src/platform/windows/windowsHttpClient.cpp
        src/platform/windows/windowsMiniHud.hpp
        src/platform/windows/windowsMiniHud.cpp
        src/platform/windows/windowsNotifier.hpp
        src/platform/windows/windowsNotifier.cpp
        src/platform/windows/windowsTextInjector.hpp
        src/platform/windows/windowsTextInjector.cpp
    )
    target_link_libraries(mesharetPlatform PRIVATE advapi32 user32 gdi32 shell32 comctl32 dwmapi winhttp ole32)
elseif(UNIX)
    find_package(CURL REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)

    target_sources(mesharetPlatform PRIVATE
        src/platform/linux/linuxAutostart.cpp
        src/platform/linux/linuxDbusBridge.hpp
        src/platform/linux/linuxDbusBridge.cpp
        src/platform/linux/linuxDesktopApp.hpp
        src/platform/linux/linuxDesktopApp.cpp
        src/platform/linux/linuxHttpClient.cpp
        src/platform/linux/linuxInputProxy.hpp
        src/platform/linux/linuxInputProxy.cpp
        src/platform/linux/linuxNotifier.hpp
        src/platform/linux/linuxNotifier.cpp
    )
    target_link_libraries(mesharetPlatform PRIVATE
        CURL::libcurl
        PkgConfig::SYSTEMD
        pthread
        dl
        m
    )
else()
    message(FATAL_ERROR "Unsupported operating system.")
endif()

target_link_libraries(mesharetPlatform
    PUBLIC mesharetCore
    PRIVATE mesharetWarnings mesharetMiniaudio
)

# ------------------------------------------------------------------------------
# 3. Entry Point A: GUI executable (mesharet)
# ------------------------------------------------------------------------------
if(WIN32)
    add_executable(mesharet WIN32
        src/app/mainGui.cpp
        src/platform/windows/mesharet.manifest
        src/platform/windows/mesharet.rc
    )
    if(MSVC)
        # Allow standard int main() while keeping /SUBSYSTEM:WINDOWS (no console flash)
        target_link_options(mesharet PRIVATE /ENTRY:mainCRTStartup)
    endif()
else()
    add_executable(mesharet src/app/mainGui.cpp)
endif()
target_link_libraries(mesharet PRIVATE mesharetPlatform mesharetWarnings)

# ------------------------------------------------------------------------------
# 4. Entry Point B: CLI executable (mesharet-cli)
# ------------------------------------------------------------------------------
add_executable(mesharet-cli src/app/mainCli.cpp)
target_link_libraries(mesharet-cli PRIVATE mesharetPlatform mesharetWarnings)

add_custom_target(updateModelsDoc
    COMMAND $<TARGET_FILE:mesharet-cli> --write-models-md "${CMAKE_SOURCE_DIR}/docs/models.md"
    DEPENDS mesharet-cli
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Updating docs/models.md from built-in C++23 model catalog"
    USES_TERMINAL
)

# ------------------------------------------------------------------------------
# 5. Unit tests (CTest)
# ------------------------------------------------------------------------------
if(mesharetBuildTests)
    enable_testing()
    add_executable(testCore tests/testCore.cpp)
    target_link_libraries(testCore PRIVATE mesharetCore mesharetWarnings)
    add_test(NAME testCore COMMAND testCore)
    add_test(
        NAME testModelsDocUpToDate
        COMMAND $<TARGET_FILE:mesharet-cli> --check-models-md "${CMAKE_SOURCE_DIR}/docs/models.md"
    )
endif()

# ------------------------------------------------------------------------------
# 6. Installation & CPack Packaging (Windows: ZIP + MSI, Linux: TAR.GZ + DEB)
# ------------------------------------------------------------------------------
include(GNUInstallDirs)

install(
    TARGETS mesharet mesharet-cli
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    COMPONENT mesharetRuntime
)

if(WIN32)
    # Bundle MSVC C++ runtime DLLs alongside the executables for portable ZIP and MSI
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${CMAKE_INSTALL_BINDIR}")
    set(CMAKE_INSTALL_SYSTEM_RUNTIME_COMPONENT mesharetRuntime)
    include(InstallRequiredSystemLibraries)
endif()

install(
    FILES
        "${CMAKE_SOURCE_DIR}/COPYING"
        "${CMAKE_SOURCE_DIR}/THIRD_PARTY_LICENSES.md"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/mesharet"
    COMPONENT mesharetRuntime
)

install(
    FILES
        "${CMAKE_SOURCE_DIR}/README.md"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/mesharet"
    COMPONENT mesharetRuntime
)

if(UNIX AND NOT APPLE)
    install(
        FILES
            "${CMAKE_SOURCE_DIR}/docs/linuxSetup.md"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/mesharet"
        COMPONENT mesharetRuntime
    )

    set(mesharetGnomeExtUuid "mesharet@kategory.de")
    set(mesharetGnomeExtSrc "${CMAKE_SOURCE_DIR}/src/platform/linux/gnomeExtension/${mesharetGnomeExtUuid}")
    set(mesharetGnomeExtDest "${CMAKE_INSTALL_DATADIR}/gnome-shell/extensions/${mesharetGnomeExtUuid}")

    install(
        FILES
            "${mesharetGnomeExtSrc}/metadata.json"
            "${mesharetGnomeExtSrc}/extension.js"
            "${mesharetGnomeExtSrc}/stylesheet.css"
            "${CMAKE_SOURCE_DIR}/COPYING"
        DESTINATION "${mesharetGnomeExtDest}"
        COMPONENT mesharetRuntime
    )
    install(
        FILES
            "${mesharetGnomeExtSrc}/schemas/org.gnome.shell.extensions.mesharet.gschema.xml"
        DESTINATION "${mesharetGnomeExtDest}/schemas"
        COMPONENT mesharetRuntime
    )
    install(
        FILES
            "${CMAKE_SOURCE_DIR}/src/assets/kategory.svg"
        DESTINATION "${mesharetGnomeExtDest}/icons"
        COMPONENT mesharetRuntime
    )

    find_program(mesharetGlibCompileSchemas glib-compile-schemas)
    if(mesharetGlibCompileSchemas)
        set(mesharetCompiledSchemaDir "${CMAKE_BINARY_DIR}/generated/gnomeSchemas")
        set(mesharetCompiledSchemaFile "${mesharetCompiledSchemaDir}/gschemas.compiled")
        add_custom_command(
            OUTPUT "${mesharetCompiledSchemaFile}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${mesharetCompiledSchemaDir}"
            COMMAND "${CMAKE_COMMAND}" -E copy
                "${mesharetGnomeExtSrc}/schemas/org.gnome.shell.extensions.mesharet.gschema.xml"
                "${mesharetCompiledSchemaDir}/org.gnome.shell.extensions.mesharet.gschema.xml"
            COMMAND "${mesharetGlibCompileSchemas}" "${mesharetCompiledSchemaDir}"
            DEPENDS "${mesharetGnomeExtSrc}/schemas/org.gnome.shell.extensions.mesharet.gschema.xml"
            COMMENT "Compiling GNOME Shell extension GSettings schema"
            VERBATIM
        )
        add_custom_target(mesharetGnomeSchemas ALL DEPENDS "${mesharetCompiledSchemaFile}")
        install(
            FILES "${mesharetCompiledSchemaFile}"
            DESTINATION "${mesharetGnomeExtDest}/schemas"
            COMPONENT mesharetRuntime
        )
    endif()

    install(
        FILES "${CMAKE_SOURCE_DIR}/src/platform/linux/packaging/de.kategory.Mesharet.desktop"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/applications"
        COMPONENT mesharetRuntime
    )
    install(
        FILES "${CMAKE_SOURCE_DIR}/src/platform/linux/packaging/de.kategory.Mesharet.desktop"
        DESTINATION "/etc/xdg/autostart"
        COMPONENT mesharetDebSystem
    )
    install(
        FILES "${CMAKE_SOURCE_DIR}/src/assets/kategory.svg"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
        RENAME "mesharet.svg"
        COMPONENT mesharetRuntime
    )
    install(
        FILES "${CMAKE_SOURCE_DIR}/src/platform/linux/packaging/99-mesharet-uinput.rules"
        DESTINATION "lib/udev/rules.d"
        COMPONENT mesharetRuntime
    )
    install(
        FILES "${CMAKE_SOURCE_DIR}/src/platform/linux/packaging/mesharet-uinput.conf"
        DESTINATION "lib/modules-load.d"
        COMPONENT mesharetRuntime
    )
    install(
        PROGRAMS
            "${CMAKE_SOURCE_DIR}/src/platform/linux/scripts/setupLinuxPermissions.sh"
            "${CMAKE_SOURCE_DIR}/src/platform/linux/scripts/installGnomeExtension.sh"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/mesharet/scripts"
        COMPONENT mesharetRuntime
    )
endif()

# CPack expects a .txt or .rtf extension for the WiX license dialog; stage in build dir
configure_file(
    "${CMAKE_SOURCE_DIR}/COPYING"
    "${CMAKE_BINARY_DIR}/generated/license.txt"
    COPYONLY
)

# Restrict CPack strictly to Mesharet's own runtime component (excluding FetchContent subproject installs)
set(CPACK_COMPONENTS_ALL mesharetRuntime)
set(CPACK_ARCHIVE_COMPONENT_INSTALL OFF)
set(CPACK_DEB_COMPONENT_INSTALL OFF)
set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};${PROJECT_NAME};mesharetRuntime;/")

set(CPACK_PACKAGE_NAME "mesharet")
set(CPACK_PACKAGE_VENDOR "Kategory")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Lean cross-platform voice dictation and text-processing tool")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/kategory/mesharet")
set(CPACK_PACKAGE_CONTACT "Jörg Kunze <info@kategory.de>")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "Mesharet")
set(CPACK_PACKAGE_EXECUTABLES "mesharet" "Mesharet")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_BINARY_DIR}/generated/license.txt")
set(CPACK_RESOURCE_FILE_README "${CMAKE_SOURCE_DIR}/README.md")

if(WIN32)
    set(CPACK_GENERATOR "ZIP;WIX")
    set(CPACK_PACKAGE_FILE_NAME "mesharet-${PROJECT_VERSION}-windows-x64")
    set(CPACK_WIX_VERSION 4)
    set(CPACK_WIX_UI_REF "WixUI_FeatureTree")
    set(CPACK_WIX_EXTENSIONS "WixToolset.Util.wixext")
    set(CPACK_WIX_CUSTOM_XMLNS "util=http://wixtoolset.org/schemas/v4/wxs/util")
    set(CPACK_WIX_UPGRADE_GUID "8E7B4F9A-3C2D-4A1E-9B6F-2D5C8E1A7F30")
    set(CPACK_WIX_PRODUCT_ICON "${CMAKE_SOURCE_DIR}/src/assets/favicon.ico")
    set(CPACK_WIX_PATCH_FILE "${CMAKE_SOURCE_DIR}/src/platform/windows/packaging/wixPatch.xml")
elseif(UNIX AND NOT APPLE)
    set(CPACK_GENERATOR "TGZ;DEB")
    set(CPACK_PACKAGE_FILE_NAME "mesharet-${PROJECT_VERSION}-linux-x64")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")

    configure_file(
        "${CMAKE_SOURCE_DIR}/src/platform/linux/packaging/cpackProjectConfig.cmake.in"
        "${CMAKE_BINARY_DIR}/generated/cpackProjectConfig.cmake"
        @ONLY
    )
    set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_BINARY_DIR}/generated/cpackProjectConfig.cmake")

    set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")
    set(CPACK_DEBIAN_PACKAGE_SECTION "utils")
    set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/kategory/mesharet")
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Jörg Kunze <info@kategory.de>")
    set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "zenity, at-spi2-core, libglib2.0-bin")

    set(mesharetDebPostinst "${CMAKE_BINARY_DIR}/generated/deb/postinst")
    configure_file(
        "${CMAKE_SOURCE_DIR}/src/platform/linux/packaging/postinst"
        "${mesharetDebPostinst}"
        COPYONLY
    )
    file(CHMOD "${mesharetDebPostinst}"
        PERMISSIONS
            OWNER_READ OWNER_WRITE OWNER_EXECUTE
            GROUP_READ GROUP_EXECUTE
            WORLD_READ WORLD_EXECUTE
    )
    set(CPACK_DEBIAN_PACKAGE_CONTROL_EXTRA "${mesharetDebPostinst}")

    find_program(mesharetDpkgShlibdeps dpkg-shlibdeps)
    if(mesharetDpkgShlibdeps)
        set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    else()
        set(CPACK_DEBIAN_PACKAGE_DEPENDS "libc6, libstdc++6, libcurl4t64 | libcurl4, libsystemd0")
    endif()
endif()

include(CPack)

# ------------------------------------------------------------------------------
# 7. Release, Packaging & Versioning Targets (Optional Python 3 helpers)
# ------------------------------------------------------------------------------
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    get_filename_component(mesharetCmakeBinDir "${CMAKE_COMMAND}" DIRECTORY)
    find_program(mesharetCpackExecutable cpack HINTS "${mesharetCmakeBinDir}")

    if(mesharetCpackExecutable)
        set(mesharetPackageDeps mesharet mesharet-cli)
        if(TARGET mesharetGnomeSchemas)
            list(APPEND mesharetPackageDeps mesharetGnomeSchemas)
        endif()

        add_custom_target(packageDist
            COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/buildSystem/packageDist.py"
                --source-dir "${CMAKE_SOURCE_DIR}"
                --build-dir "${CMAKE_BINARY_DIR}"
                --cpack "${mesharetCpackExecutable}"
                --config "$<CONFIG>"
            DEPENDS ${mesharetPackageDeps}
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            COMMENT "Signing (Windows) and creating distribution packages in dist/"
            USES_TERMINAL
        )
    endif()

    add_custom_target(releasePatch
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/buildSystem/bumpVersion.py"
            --mesharet-cli "$<TARGET_FILE:mesharet-cli>" patch
        DEPENDS mesharet-cli
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Bumping patch version, rotating docs/TODO.md, docs/CHANGELOG.md & NEWS, updating ChangeLog & docs/models.md, tagging, and pushing"
        USES_TERMINAL
    )
    add_custom_target(releaseMinor
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/buildSystem/bumpVersion.py"
            --mesharet-cli "$<TARGET_FILE:mesharet-cli>" minor
        DEPENDS mesharet-cli
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Bumping minor version, rotating docs/TODO.md, docs/CHANGELOG.md & NEWS, updating ChangeLog & docs/models.md, tagging, and pushing"
        USES_TERMINAL
    )
    add_custom_target(releaseMajor
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/buildSystem/bumpVersion.py"
            --mesharet-cli "$<TARGET_FILE:mesharet-cli>" major
        DEPENDS mesharet-cli
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Bumping major version, rotating docs/TODO.md, docs/CHANGELOG.md & NEWS, updating ChangeLog & docs/models.md, tagging, and pushing"
        USES_TERMINAL
    )

    if(mesharetBuildTests)
        add_test(
            NAME testBumpVersion
            COMMAND "${Python3_EXECUTABLE}" -B -m unittest discover -s "${CMAKE_SOURCE_DIR}/tests" -p "testBumpVersion.py"
        )
        add_test(
            NAME testPackaging
            COMMAND "${Python3_EXECUTABLE}" -B -m unittest discover -s "${CMAKE_SOURCE_DIR}/tests" -p "testPackaging.py"
        )
    endif()
endif()
