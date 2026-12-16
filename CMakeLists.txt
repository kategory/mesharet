# SPDX-FileCopyrightText: 2026 Jörg Kunze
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
    VERSION 0.2.0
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
    "${CMAKE_SOURCE_DIR}/core/versionInfo.hpp.in"
    "${CMAKE_BINARY_DIR}/generated/core/versionInfo.hpp"
    @ONLY
)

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
    core/aiConfig.hpp
    core/aiConfig.cpp
    core/greeting.hpp
    core/greeting.cpp
    core/httpClient.hpp
    core/interactionModel.hpp
    core/interactionModel.cpp
    core/licenseInfo.hpp
    core/licenseInfo.cpp
    core/mistralClient.hpp
    core/mistralClient.cpp
    core/userConfig.hpp
    core/userConfig.cpp
    core/vadAudioBuffer.hpp
    core/vadAudioBuffer.cpp
    core/wavEncoder.hpp
    core/wavEncoder.cpp
)
target_include_directories(mesharetCore
    PUBLIC
        "${CMAKE_SOURCE_DIR}"
        "${CMAKE_BINARY_DIR}/generated"
)
target_link_libraries(mesharetCore
    PRIVATE
        mesharetWarnings
        nlohmann_json::nlohmann_json
)

# ------------------------------------------------------------------------------
# 2. Platform adapter library (OS-specific glue code)
# ------------------------------------------------------------------------------
add_library(mesharetPlatform STATIC
    platform/audioCapture.hpp
    platform/desktopApp.hpp
    platform/httpClientFactory.hpp
    platform/miniaudioCapture.hpp
    platform/miniaudioCapture.cpp
    platform/notifier.hpp
    platform/consoleNotifier.hpp
    platform/consoleNotifier.cpp
)

if(WIN32)
    target_sources(mesharetPlatform PRIVATE
        platform/windows/resource.hpp
        platform/windows/windowsDesktopApp.hpp
        platform/windows/windowsDesktopApp.cpp
        platform/windows/windowsHttpClient.hpp
        platform/windows/windowsHttpClient.cpp
        platform/windows/windowsMiniHud.hpp
        platform/windows/windowsMiniHud.cpp
        platform/windows/windowsNotifier.hpp
        platform/windows/windowsNotifier.cpp
        platform/windows/windowsTextInjector.hpp
        platform/windows/windowsTextInjector.cpp
    )
    target_link_libraries(mesharetPlatform PRIVATE user32 gdi32 shell32 comctl32 dwmapi winhttp ole32)
elseif(UNIX)
    find_package(CURL REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)

    target_sources(mesharetPlatform PRIVATE
        platform/linux/linuxDbusBridge.hpp
        platform/linux/linuxDbusBridge.cpp
        platform/linux/linuxDesktopApp.hpp
        platform/linux/linuxDesktopApp.cpp
        platform/linux/linuxHttpClient.cpp
        platform/linux/linuxInputProxy.hpp
        platform/linux/linuxInputProxy.cpp
        platform/linux/linuxNotifier.hpp
        platform/linux/linuxNotifier.cpp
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
        src/mainGui.cpp
        platform/windows/mesharet.manifest
        platform/windows/mesharet.rc
    )
    if(MSVC)
        # Allow standard int main() while keeping /SUBSYSTEM:WINDOWS (no console flash)
        target_link_options(mesharet PRIVATE /ENTRY:mainCRTStartup)
    endif()
else()
    add_executable(mesharet src/mainGui.cpp)
endif()
target_link_libraries(mesharet PRIVATE mesharetPlatform mesharetWarnings)

# ------------------------------------------------------------------------------
# 4. Entry Point B: CLI executable (mesharet-cli)
# ------------------------------------------------------------------------------
add_executable(mesharet-cli src/mainCli.cpp)
target_link_libraries(mesharet-cli PRIVATE mesharetPlatform mesharetWarnings)

# ------------------------------------------------------------------------------
# 5. Unit tests (CTest)
# ------------------------------------------------------------------------------
if(mesharetBuildTests)
    enable_testing()
    add_executable(testCore tests/testCore.cpp)
    target_link_libraries(testCore PRIVATE mesharetCore mesharetWarnings)
    add_test(NAME testCore COMMAND testCore)
endif()

# ------------------------------------------------------------------------------
# 6. License & Attribution Packaging (bundled with all binary releases)
# ------------------------------------------------------------------------------
install(
    FILES
        "${CMAKE_SOURCE_DIR}/COPYING"
        "${CMAKE_SOURCE_DIR}/THIRD_PARTY_LICENSES.md"
    DESTINATION share/licenses/mesharet
)

# ------------------------------------------------------------------------------
# 7. Release & Versioning Targets (SemVer bump, rotation, Git tag & push)
# ------------------------------------------------------------------------------
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
    add_custom_target(releasePatch
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/scripts/bumpVersion.py" patch
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Bumping patch version, rotating TASKS.md & CHANGELOG.md, tagging, and pushing"
        USES_TERMINAL
    )
    add_custom_target(releaseMinor
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/scripts/bumpVersion.py" minor
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Bumping minor version, rotating TASKS.md & CHANGELOG.md, tagging, and pushing"
        USES_TERMINAL
    )
    add_custom_target(releaseMajor
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_SOURCE_DIR}/scripts/bumpVersion.py" major
        WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
        COMMENT "Bumping major version, rotating TASKS.md & CHANGELOG.md, tagging, and pushing"
        USES_TERMINAL
    )

    if(mesharetBuildTests)
        add_test(
            NAME testBumpVersion
            COMMAND "${Python3_EXECUTABLE}" -B -m unittest discover -s "${CMAKE_SOURCE_DIR}/tests" -p "testBumpVersion.py"
        )
    endif()
endif()
