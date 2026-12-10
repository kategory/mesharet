cmake_minimum_required(VERSION 3.25)

project(
    mesharet
    VERSION 0.1.0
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
    core/greeting.hpp
    core/greeting.cpp
    core/interactionModel.hpp
    core/interactionModel.cpp
)
target_include_directories(mesharetCore
    PUBLIC
        "${CMAKE_SOURCE_DIR}"
        "${CMAKE_BINARY_DIR}/generated"
)
target_link_libraries(mesharetCore PRIVATE mesharetWarnings)

# ------------------------------------------------------------------------------
# 2. Platform adapter library (OS-specific glue code)
# ------------------------------------------------------------------------------
add_library(mesharetPlatform STATIC
    platform/desktopApp.hpp
    platform/notifier.hpp
    platform/consoleNotifier.hpp
    platform/consoleNotifier.cpp
)

if(WIN32)
    target_sources(mesharetPlatform PRIVATE
        platform/windows/resource.hpp
        platform/windows/windowsDesktopApp.hpp
        platform/windows/windowsDesktopApp.cpp
        platform/windows/windowsMiniHud.hpp
        platform/windows/windowsMiniHud.cpp
        platform/windows/windowsNotifier.hpp
        platform/windows/windowsNotifier.cpp
        platform/windows/windowsTextInjector.hpp
        platform/windows/windowsTextInjector.cpp
    )
    target_link_libraries(mesharetPlatform PRIVATE user32 gdi32 shell32 dwmapi)
elseif(UNIX)
    target_sources(mesharetPlatform PRIVATE
        platform/linux/linuxDesktopApp.hpp
        platform/linux/linuxDesktopApp.cpp
        platform/linux/linuxNotifier.hpp
        platform/linux/linuxNotifier.cpp
    )
else()
    message(FATAL_ERROR "Unsupported operating system.")
endif()

target_link_libraries(mesharetPlatform
    PUBLIC mesharetCore
    PRIVATE mesharetWarnings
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
