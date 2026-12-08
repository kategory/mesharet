# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

### Added
- **Project Governance & Documentation (`AGENTS.md`, `TASKS.md`, `CHANGELOG.md`, `DECISIONS.md`, `README.md`, `GEMINI.md`, `internal/`)**:
  - Established English-only repository guidelines in `AGENTS.md` adopting Kategory branding (3-tier typography, RGB/Hex color palette, Kategory logo assets), `KATEGORY_TEMPORARY` out-of-source directory rules (`build`, `dist`, `temp`), OS-standard config paths (`%APPDATA%\mesharet\`, `~/.config/mesharet/`), cross-language CamelCase conventions, `.clang-format` / `.clang-tidy` / `.editorconfig` / `.gitattributes` formatting, static-analysis, and LF line-ending rules, `internal/` exclusion, and Git-tag release workflows.
  - Translated existing `GEMINI.md`, `BRIEFING.md`, and `README.md` into English and copied Kategory logo assets (`assets/kategory.svg`, `assets/kategory.png`, `assets/favicon.ico`) from `Sunshine`.
- **Linux & WSL2 Setup Documentation (`docs/linuxSetup.md`, `README.md`, `AGENTS.md`)**:
  - Added concise bullet-point Debian 13 / WSL2 quick reference covering required packages (`g++`, `cmake`, `ninja-build`, `git`, `zenity`, `at-spi2-core`, `clang-format`, `clang-tidy`), `wsl -d Debian` & `/mnt/<drive>/` access, `KATEGORY_TEMPORARY` configuration, CMake preset commands, and invoking all three run modes.
- **Milestone 1: C++23 Core, Platform Adapters & Dual Entry Points (`CMakeLists.txt`, `CMakePresets.json`, `core/`, `platform/`, `src/`, `tests/`)**:
  - Target-based CMake (>= 3.25) configuration with C++23, `CMAKE_EXPORT_COMPILE_COMMANDS=ON`, Debug and Release Ninja presets (`windows`, `windowsRelease`, `linux`, `linuxRelease`, `windowsLocal`, `windowsLocalRelease`, `linuxLocal`, `linuxLocalRelease`), MSVC `/utf-8`, GCC >= 14 enforcement, and generated `versionInfo.hpp`.
  - Static library `mesharetCore` (`mesharet::core::getGreeting()` using `std::expected<std::string, std::string>`).
  - Platform abstraction `mesharet::platform::INotifier` with `ConsoleNotifier` (`std::println` + UTF-8 console setup on Windows), `WindowsNotifier` (`MessageBoxW` with UTF-8 to UTF-16 conversion), and `LinuxNotifier` (`zenity` / `kdialog` / `xmessage` with automatic `stdout` fallback on headless systems).
  - Two executables: `mesharet` (GUI entry point, `/SUBSYSTEM:WINDOWS` on Windows with embedded `PerMonitorV2` DPI-awareness and Common Controls v6 manifest) and `mesharet-cli` (CLI entry point, `/SUBSYSTEM:CONSOLE` on Windows).
  - Automated `CTest` unit tests for `mesharetCore` (`tests/testCore.cpp`).
