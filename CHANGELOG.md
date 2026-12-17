<!--
    SPDX-FileCopyrightText: 2026 Jörg Kunze
    SPDX-License-Identifier: GPL-3.0-or-later

    This file is part of Mesharet.

    Mesharet is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 3 of the License, or
    (at your option) any later version.

    Mesharet is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.
-->

# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [v0.3.0] - 2026-12-17

### Added
- **GitHub Actions CI & Automated Multi-Platform Release Packaging (`.github/workflows/ci.yml`, `.github/workflows/release.yml`, `README.md`)**:
  - Added `.github/workflows/ci.yml` running Windows (`windows-latest`, MSVC + Ninja) and Linux (`ubuntu-24.04`, GCC 14 + Ninja) builds and CTest suites on every push, pull request, and release tag, plus a live CI status badge in `README.md`.
  - Upgraded `.github/workflows/release.yml` so pushing a `vX.Y.Z` tag builds, tests, and packages all four installation deliverables (`windows-x64.zip`, `windows-x64.msi`, `linux-x64.tar.gz`, `amd64.deb`) plus `SHA256SUMS.txt` and attaches them automatically to the GitHub Release (with automatic Azure Trusted Signing for Windows `.exe` and `.msi` whenever the corresponding GitHub Secrets are configured).
- **Cross-Platform CPack Packaging & Windows Azure Trusted Signing (`CMakeLists.txt`, `CMakePresets.json`, `scripts/packageDist.py`, `scripts/signWindows.py`, `platform/windows/packaging/`, `platform/linux/packaging/`, `tests/testPackaging.py`, `README.md`)**:
  - Configured CMake `install(...)` (`mesharetRuntime` component, cleanly excluding `FetchContent` subproject install rules) and `include(CPack)` with `packagePresets` to build four distribution artifacts into `dist/`:
    - **Windows:** `mesharet-<version>-windows-x64.zip` (portable archive with bundled MSVC runtime DLLs) and `mesharet-<version>-windows-x64.msi` (WiX v4/v5 installer with Start Menu shortcut, Kategory icon, GPLv3 license dialog, fixed `UpgradeCode`, and `PATH` registration for `mesharet-cli`).
    - **Linux:** `mesharet-<version>-linux-x64.tar.gz` (portable archive) and `mesharet_<version>_amd64.deb` (Debian package with `mesharet`, `mesharet-cli`, GNOME Shell extension + compiled GSettings schema, `.desktop` launcher, icon, `udev` / `modules-load.d` rules, `postinst` setup hook, and automatic `dpkg-shlibdeps` dependency resolution when available).
  - Added optional Python 3 stdlib helper scripts (`scripts/signWindows.py`, `scripts/packageDist.py`) and the CMake `packageDist` target that signs `mesharet.exe`, `mesharet-cli.exe`, and the `.msi` via Microsoft `signtool.exe` + Azure Trusted Signing (reading config from environment variables, `%APPDATA%\mesharet\config.json`, or `~/.nala/sunshine.json` fallback) and copies clean deliverables into `<KATEGORY_TEMPORARY>/mesharet/dist` (or `./dist`).
  - Added unit tests (`tests/testPackaging.py`) registered in CTest as `testPackaging`.
- **Persistent JSON User Configuration & Tray Configuration Dialog (`core/userConfig.*`, `core/aiConfig.cpp`, `platform/windows/windowsDesktopApp.*`, `platform/linux/linuxDbusBridge.*`, `platform/linux/linuxDesktopApp.*`, `platform/linux/gnomeExtension/`, `tests/testCore.cpp`, `DECISIONS.md`)**:
  - Added cross-platform JSON configuration persistence (`config.json` via existing `nlohmann/json` dependency, documented in `DECISIONS.md` ADR-011) stored under `%APPDATA%\mesharet\config.json` on Windows and `$XDG_CONFIG_HOME/mesharet/config.json` (fallback `~/.config/mesharet/config.json`) on Linux, preserving unknown fields on save.
  - Enforced strict `0600` owner-only file permissions on Linux/POSIX when creating or writing `config.json`.
  - Updated `core::resolveMistralApiKey()` to support both `MISTRAL_API_KEY` and `config.json` (`mistralApiKey`), with `MISTRAL_API_KEY` taking precedence for temporary per-shell overrides.
  - Added a `Configuration...` entry to the Windows system tray menu (opening a native DPI-aware Win32 modal dialog with masked input, Show/Hide toggle, config path display, and live `MistralClient` refresh) and to the Linux GNOME Shell top-bar menu (opening a `ModalDialog` with `St.PasswordEntry` backed by `GetConfig` / `SetMistralApiKey` Session D-Bus methods).
  - Added automated `CTest` unit coverage in `tests/testCore.cpp` for config load/save round-tripping, unknown-field preservation, env-var override precedence, malformed JSON error handling, and POSIX `0600` permissions.

### Changed
- **Linux Reverse-DNS & GNOME Extension Namespace (`kategory.org` → `kategory.de`)**:
  - Renamed the GNOME Shell extension UUID and directory from `mesharet@kategory.org` to `mesharet@kategory.de`, the Session D-Bus service/object/interface namespace from `org.kategory.Mesharet` (`/org/kategory/Mesharet`) to `de.kategory.Mesharet` (`/de/kategory/Mesharet`), and the FreeDesktop launcher from `org.kategory.Mesharet.desktop` to `de.kategory.Mesharet.desktop` across CMake, C++ Linux adapters, GNOME extension, packaging scripts, and documentation.

## [v0.2.0] - 2026-12-16

### Added
- **Automated SemVer Release Workflow & README Version Badge (`scripts/bumpVersion.py`, `CMakeLists.txt`, `tests/testBumpVersion.py`, `.github/workflows/release.yml`, `README.md`)**:
  - Added cross-platform release script (`scripts/bumpVersion.py`) and three CMake custom targets (`releasePatch`, `releaseMinor`, `releaseMajor`) that enforce a clean Git working tree, synchronize via `git pull --ff-only`, bump `project(mesharet VERSION ...)` in `CMakeLists.txt`, rotate `TASKS.md` (`## Done`, omitting empty template subsections) and `CHANGELOG.md` (`## [Unreleased]`) into `## [vX.Y.Z] - YYYY-MM-DD`, commit the release files (`Release vX.Y.Z`), create an annotated tag (`vX.Y.Z`), and push both the branch and tag to `origin`.
  - Added GitHub Actions release workflow (`.github/workflows/release.yml`) that triggers on SemVer `vX.Y.Z` tags, extracts the matching section from `CHANGELOG.md` (with `--generate-notes` fallback), and publishes a GitHub Release automatically.
  - Added automated unit & Git integration tests (`tests/testBumpVersion.py`) registered in CTest as `testBumpVersion`.
  - Added automatic Shields.io GitHub tag version badge (Kategory Dark Blue `#1976E1`) and GPLv3 license badge to `README.md`.
- **FSF-Compliant GNU GPLv3 Licensing & Notices (`COPYING`, `THIRD_PARTY_LICENSES.md`, `core/licenseInfo.*`, `src/mainCli.cpp`, `platform/windows/`, `platform/linux/gnomeExtension/`, `README.md`, `AGENTS.md`, `CMakeLists.txt`)**:
  - Added verbatim official GNU GPLv3 text as `COPYING` and third-party license attributions (`nlohmann/json`, `miniaudio`, plus Linux dynamic system libraries) in `THIRD_PARTY_LICENSES.md`, with CMake `install()` packaging rules and GNOME extension license bundling.
  - Added combined SPDX (`GPL-3.0-or-later`) + classic FSF GPLv3 headers across all comment-capable repository files and documented mandatory licensing maintenance rules in `AGENTS.md` and `README.md`.
  - Added `core/licenseInfo.{hpp,cpp}`, GNU-style `mesharet-cli --version` output, and `About Mesharet (משרת)...` dialogs (crediting **Kategory** under GNU GPLv3) accessible from both the system tray / top-bar menu and the Mini-HUD (`[i]` pill) on Windows (`TaskDialogIndirect` with clickable license hyperlink) and Linux GNOME Shell (`ModalDialog` with clickable license link).
- **Milestone 4 (Linux Wayland GNOME Parity & `libcurl` HTTPS Client): Compositor-Independent `evdev`/`uinput` Stage-1 Proxy, `sd-bus` Session D-Bus Daemon, Thin GNOME 48 Shell Extension, Setup Scripts & Android/Bash Roadmap (`CMakeLists.txt`, `platform/linux/`, `scripts/`, `AGENTS.md`, `DECISIONS.md`, `docs/linuxSetup.md`)**:
  - Replaced the Linux HTTP stub (`platform/linux/linuxHttpClient.cpp`) with a full `libcurl` HTTPS adapter (`postJson` and in-RAM `curl_mime` `postMultipart`), enabling end-to-end Mistral transcription (`voxtral-mini-transcribe-3-0`) and revision (`mistral-small-2603`) in both `mesharet-cli` and `mesharet` on Linux.
  - Added compositor-independent kernel input engine (`platform/linux/linuxInputProxy.{hpp,cpp}`) using `evdev` + `/dev/uinput`: Stage 0 never grabs keyboards; Stage 1 waits for held keys to release before acquiring `EVIOCGRAB`, transparently forwards all unswallowed events to a virtual keyboard, swallows active control keys (`Space`, `Enter`/Numpad `Enter`, `Shift+Enter`, `Tab`, `Backspace`, Arrows, `Esc`) and reserved `Left Alt + A..Z` mode chords (preserving `Right Alt` / `AltGr`, `Alt+Tab`, `Alt+F4`), passively observes mouse clicks without grabbing pointers, and injects `Ctrl+V` (or `Ctrl+Shift+V` for Linux terminals) + follow-up keys.
  - Added Session D-Bus service (`platform/linux/linuxDbusBridge.{hpp,cpp}`, `org.kategory.Mesharet` via `sd-bus`) with single-instance enforcement and a compositor-agnostic `ShellBridge` callback interface.
  - Upgraded `LinuxDesktopApp` (`platform/linux/linuxDesktopApp.{hpp,cpp}`) to full Windows parity: live `miniaudio` RAM capture + `VadAudioBuffer` pre-roll/typing-click gate, FIFO Mistral worker thread, non-blocking timer-sequenced paste & clipboard snapshot/restore, same-window click vs. cross-window focus-switch clipboard safety net, and headless fallback when no display is present.
  - Added thin GNOME 48 Shell extension (`platform/linux/gnomeExtension/mesharet@kategory.org/`) providing a native top-bar Kategory indicator & mode menu, non-focus-stealing always-on-top draggable Mini-HUD (Kategory CI palette), focus-free Wayland clipboard via `St.Clipboard`, `<Control><Shift>h` global shortcut, and `notify::focus-window` focus tracking.
  - Added one-time setup scripts (`scripts/setupLinuxPermissions.sh` for udev `/dev/uinput` + `input` group and `scripts/installGnomeExtension.sh`), updated `docs/linuxSetup.md`, and documented Linux Wayland GNOME (`ADR-007`) plus future Android IME and Linux Bash-extension architectural alignment (`ADR-008`, `AGENTS.md`).
- **Milestone 3 (Live Audio, Automatic VAD & Async Mistral Pipeline): Centralized AI Config, In-RAM `miniaudio` Capture, `WinHTTP` Adapter, Async FIFO Worker & CLI Dictation (`CMakeLists.txt`, `core/aiConfig.*`, `core/wavEncoder.*`, `core/vadAudioBuffer.*`, `core/httpClient.hpp`, `core/mistralClient.*`, `platform/audioCapture.hpp`, `platform/miniaudioCapture.*`, `platform/httpClientFactory.hpp`, `platform/windows/windowsHttpClient.*`, `platform/linux/linuxHttpClient.cpp`, `src/mainCli.cpp`, `tests/testCore.cpp`, `DECISIONS.md`)**:
  - Pinned header-only dependencies via CMake `FetchContent` (`nlohmann/json` `v3.12.0` and `miniaudio` `0.11.26`), stored strictly inside `<KATEGORY_TEMPORARY>/mesharet/build/<preset>/_deps/`.
  - Added centralized C++23 model and mode configuration (`core/aiConfig.{hpp,cpp}`) defaulting to `voxtral-mini-transcribe-3-0` (batch STT) and `mistral-small-2603` (`reasoning_effort: "none"`), with `Raw Transcript` (`R - Raw`, STT-only), `Proofread` (`P - Proofread`, STT + spelling/capitalization/punctuation/grammar LLM that omits/strips trailing periods on non-sentence fragments, headings, and bullet/to-do items), `Command Line` (`T - Terminal`), plus reserved `Copy Edit`, `Editorial`, ad-hoc context prompt, and Voxtral `context_bias` slots.
  - Added pure C++23 in-RAM WAV encoder (`core/wavEncoder.*`), thread-safe RMS VAD + 450 ms pre-roll ring buffer with 300 ms typing-click suppression (`core/vadAudioBuffer.*`), and platform-independent `MistralClient` (`core/mistralClient.*`) backed by `core::IHttpClient` (with zero-dependency `WinHTTP` implementation on Windows and Linux stub).
  - Replaced Milestone 2's simulated-speech prototype (`F9`, `Left Alt+S`, `[+ Speech]` button, pre-filled static text) in `WindowsDesktopApp`, `WindowsMiniHud`, and `InteractionController` with live `miniaudio` microphone capture (16 kHz mono PCM in RAM, active only in Stage 1), automatic VAD `hasSpeech` transitions, a FIFO background worker thread with `PROCESSING` HUD state and latency reporting, and safety-net clipboard rescue for in-flight or interrupted utterances.
  - Added CLI testing commands to `mesharet-cli` (`--models`, `--record`, `--transcribe <wav>`, `--test-llm <text>`, `--mode raw|proofread|copyedit|editorial|terminal`) and expanded `CTest` unit coverage (`testCore`) for `aiConfig`, `wavEncoder`, `vadAudioBuffer`, `mistralClient` (mock HTTP), and live-audio `InteractionController` transitions.
- **Project Governance & Documentation (`AGENTS.md`, `TASKS.md`, `CHANGELOG.md`, `DECISIONS.md`, `README.md`, `GEMINI.md`, `internal/`)**:
  - Established English-only repository guidelines in `AGENTS.md` adopting Kategory branding (3-tier typography, RGB/Hex color palette, Kategory logo assets), `KATEGORY_TEMPORARY` out-of-source directory rules (`build`, `dist`, `temp`), OS-standard config paths (`%APPDATA%\mesharet\`, `~/.config/mesharet/`), cross-language CamelCase conventions, `.clang-format` / `.clang-tidy` / `.editorconfig` / `.gitattributes` formatting, static-analysis, and LF line-ending rules, `internal/` exclusion, and Git-tag release workflows.
  - Translated existing `GEMINI.md`, `BRIEFING.md`, and `README.md` into English and copied Kategory logo assets (`assets/kategory.svg`, `assets/kategory.png`, `assets/favicon.ico`) from `Sunshine`.
- **Linux & WSL2 Setup Documentation (`docs/linuxSetup.md`, `README.md`, `AGENTS.md`)**:
  - Added concise bullet-point Debian 13 / WSL2 quick reference covering required packages (`g++`, `cmake`, `ninja-build`, `git`, `zenity`, `at-spi2-core`, `clang-format`, `clang-tidy`), `wsl -d Debian` & `/mnt/<drive>/` access, `KATEGORY_TEMPORARY` configuration, CMake preset commands, and invoking all three run modes.
- **Milestone 2 (Windows Interaction Prototype): System Tray, Global Hotkey, Non-Focus-Stealing Mini-HUD, `hasSpeech` State Machine, Hybrid Text Injection & Focus/Mouse Safety Net (`docs/mainIdeaSpecification.md`, `core/interactionModel.*`, `platform/desktopApp.hpp`, `platform/windows/`, `platform/linux/linuxDesktopApp.*`, `src/mainGui.cpp`, `tests/testCore.cpp`)**:
  - Updated UX specification (`docs/mainIdeaSpecification.md` v2) and architecture decisions (`DECISIONS.md` ADR-004, ADR-005) for cross-platform Behavioral Isomorphism, deterministic spacing (no cursor-context reading), `hasSpeech` passthrough, Arrow/Numpad-Enter commit keys, refined same-window vs. cross-window mouse/focus safety net, and deferred pure-mouse backlog.
  - Added platform-independent C++23 2-Stage interaction state machine (`mesharet::core::InteractionController`) covering Stage 0 (Idle) and Stage 1 (Listening), `hasSpeech` gating (all control keys pass through 1:1 when `hasSpeech == false`, while `Esc` always exits), commit keys (`Enter` / Numpad `Enter`, `Shift+Enter`, `Space`, `Tab`, `Backspace`, `↑ ↓ ← →`, `Esc`), Command-Line mode (`Enter` insert-only), Double-Enter safety mode, and same-window/cross-window safety-net transitions, with full `CTest` coverage.
  - Added Windows desktop prototype (`mesharet.exe`) running in the Windows System Tray (embedded Kategory `assets/favicon.ico` via `mesharet.rc`, single-instance mutex, `TaskbarCreated` recovery, and tray context menu) with global hotkey `Ctrl+Shift+H` (`RegisterHotKey`).
  - Added Stage-1-only Win32 hooks (`WH_KEYBOARD_LL`, non-blocking observer `WH_MOUSE_LL`, and `EVENT_SYSTEM_FOREGROUND` WinEvent hook) that stay completely uninstalled in Stage 0, ignore injected events and `Ctrl`/`Alt`/`Win` shortcuts (preserving `Alt+Tab`, `Alt+F4`, etc.), support prototype speech simulation (`Left Alt + S` with menu-mask suppression, `F9`, or HUD `[+ Speech]`), and enforce the same-window click vs. cross-window switch clipboard safety net.
  - Added non-blocking timer-sequenced hybrid `WindowsTextInjector`: types the 1st Unicode code point via `SendInput(KEYEVENTF_UNICODE)` (opening active cell-edit mode in Excel, LibreOffice Calc, and Google Sheets without triggering Windows 11's multi-character `VK_PACKET` coalescing bug), pauses 25 ms, pastes the remaining text atomically via `CF_UNICODETEXT` + `Ctrl+V` (with Windows 11 Clipboard History exclusion and delayed plain-text clipboard restoration), and sends follow-up keys (`Enter`, `Shift+Enter`, `Tab`, extended `Arrow` keys) after 45 ms.
  - Added DPI-aware, non-focus-stealing, freely draggable Win32 Mini-HUD (`WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW`, Kategory CI colors, remembers dragged position) displaying **Speech Ready**, **Listening (free typing)**, and temporary **Clipboard Alert** states, with a persistent Speech Buffer indicator pill (Kategory Orange when speech is buffered, Gray when empty; clickable in the prototype to simulate speech), clickable mode switcher (`R - Raw` / `T - Terminal`), and `[Esc]` stop control.
  - Added `LinuxDesktopApp` placeholder preserving existing Linux/WSL `mesharet` compilation and notification behavior until the Wayland/Bash/CLI phases.
- **Milestone 1: C++23 Core, Platform Adapters & Dual Entry Points (`CMakeLists.txt`, `CMakePresets.json`, `core/`, `platform/`, `src/`, `tests/`)**:
  - Target-based CMake (>= 3.25) configuration with C++23, `CMAKE_EXPORT_COMPILE_COMMANDS=ON`, Debug and Release Ninja presets (`windows`, `windowsRelease`, `linux`, `linuxRelease`, `windowsLocal`, `windowsLocalRelease`, `linuxLocal`, `linuxLocalRelease`), MSVC `/utf-8`, GCC >= 14 enforcement, and generated `versionInfo.hpp`.
  - Static library `mesharetCore` (`mesharet::core::getGreeting()` using `std::expected<std::string, std::string>`).
  - Platform abstraction `mesharet::platform::INotifier` with `ConsoleNotifier` (`std::println` + UTF-8 console setup on Windows), `WindowsNotifier` (`MessageBoxW` with UTF-8 to UTF-16 conversion), and `LinuxNotifier` (`zenity` / `kdialog` / `xmessage` with automatic `stdout` fallback on headless systems).
  - Two executables: `mesharet` (GUI entry point, `/SUBSYSTEM:WINDOWS` on Windows with embedded `PerMonitorV2` DPI-awareness and Common Controls v6 manifest) and `mesharet-cli` (CLI entry point, `/SUBSYSTEM:CONSOLE` on Windows).
  - Automated `CTest` unit tests for `mesharetCore` (`tests/testCore.cpp`).

### Fixed
- **Linux Wayland Spreadsheet Cell-Edit Mode for Google Sheets (`platform/linux/linuxInputProxy.*`, `platform/linux/linuxDesktopApp.*`)**:
  - Added layout-independent cell-edit mode opening (`KEY_1` + 40 ms settle + `KEY_BACKSPACE` right before `Ctrl+V`) for GUI apps and increased post-paste settle delay to 90 ms before sending follow-up `Enter`/`Tab`/Arrow keys, matching Windows ADR-004 so Google Sheets commits the open cell and advances to the next row (`Enter`) or column (`Tab`) instead of staying on the same cell.
- **Adaptive VAD Noise Floor, GNOME Terminal (`org.gnome.Terminal`) Paste Shortcut & Mistral Transient 5xx Retries (`core/vadAudioBuffer.*`, `core/aiConfig.hpp`, `core/mistralClient.cpp`, `platform/linux/linuxDesktopApp.cpp`, `tests/testCore.cpp`)**:
  - Added adaptive ambient noise-floor tracking to `core::VadAudioBuffer` (`adaptiveNoiseFloor`, `noiseFloorMultiplier = 2.0`, `maxInitialNoiseFloorSeed = 0.06`) so microphones with higher steady background noise (~0.04 RMS) keep the HUD speech indicator neutral gray (`Mic`) during silence and switch to orange (`Speech`) only when real speech starts.
  - Added `"org.gnome.terminal"` (GNOME Terminal's Wayland `wm_class`, alongside additional Linux terminal emulators) to `isTerminalWmClass()` so `mesharet` sends `Ctrl+Shift+V` instead of `Ctrl+V` when pasting into terminal editors like `nano`.
  - Added bounded automatic retries (up to 2 retries with backoff) for transient Mistral HTTP `429`/`500`/`502`/`503`/`504` responses (e.g., intermittent `HTTP 502: authentication service unreachable`) in `core::MistralClient`, with unit tests in `tests/testCore.cpp`.
- **Linux GUI Dialogs (`platform/linux/linuxNotifier.cpp`)**: Added `--no-markup` to the `zenity --info` invocation so plain-text messages containing characters like `&`, `<`, or `>` are not misinterpreted as Pango markup.
- **Linux Build (`platform/linux/linuxDesktopApp.cpp`)**: Updated `LinuxDesktopApp::run()` to reference `core::dictationModeLabel(interactionConfig.initialMode)` instead of the removed Milestone 2 `InteractionConfig::staticTestText` field, and removed redundant `std::move` calls on the now trivially-copyable `InteractionConfig`.
