<!--
    Copyright (C) 2026 Jörg Kunze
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

# mesharet – Project Guidelines and Conventions

This document defines the binding architectural, stylistic, branding, and workflow rules for the C++23 project **mesharet** (by **Kategory**). All developers and AI agents must follow these guidelines.

---

## 1. Language Policy (GitHub Publication)

* **Repository Language:** All files, file names, code comments, identifiers, commit messages, documentation (`AGENTS.md`, `README.md`, `docs/CHANGELOG.md`, `docs/TODO.md`, `docs/DECISIONS.md`, `docs/SECURITY.md`), and UI/CLI strings must be written in **English**.
* **Agent Communication:** AI agents must always respond in **English** across all threads of this project, even if the user occasionally writes a prompt in German.

---

## 2. Project Structure, Paths & Files

### 2.1 Target Directories (`build`, `dist`, `temp`) & `KATEGORY_TEMPORARY`

Three platform-independent directory names are used across all operating systems and scripts:

| Directory | Purpose | When `KATEGORY_TEMPORARY` is set | When `KATEGORY_TEMPORARY` is **not** set (Fallback) |
| :--- | :--- | :--- | :--- |
| **`build`** | CMake configuration, Ninja files, object files, compiled binaries, CTest output | `<KATEGORY_TEMPORARY>/mesharet/build/<preset>` | `./build/<preset>` *(listed in `.gitignore`)* |
| **`dist`** | Final release deliverables (`*-install.exe`, `*-install.pdf`, packages) | `<KATEGORY_TEMPORARY>/mesharet/dist` | `./dist` *(listed in `.gitignore`)* |
| **`temp`** | Runtime and test temporary/intermediate files | `<KATEGORY_TEMPORARY>/mesharet/temp` | OS temp (`std::filesystem::temp_directory_path() / "mesharet"`) or `./temp` *(listed in `.gitignore`)* |

* **Zero-Pollution Rule (when `KATEGORY_TEMPORARY` is set):** No temporary files, intermediate files, or build artifacts may ever be created inside the project source tree.
* **Fallback Rule (when `KATEGORY_TEMPORARY` is not set):** Standard platform/local paths are permitted; all local fallback directories (`build/`, `dist/`, `temp/`) must remain listed in `.gitignore`.

### 2.2 User Configuration Directory (OS Standards, Outside Repository)

General user settings for `mesharet` (such as API keys or personal defaults) are stored in the operating system's standard configuration location — never inside the repository:

* **Windows:** `%APPDATA%\mesharet\`
* **Linux:** `$XDG_CONFIG_HOME/mesharet/` (fallback: `~/.config/mesharet/`)
* **Strict Rule:** Configuration directories may hold **only configuration files** (JSON, INI, etc.). Executable programs, shared libraries, or external SDKs/tools must **never** be placed there (on Windows, binaries/tools belong under `%LOCALAPPDATA%\Programs\<ToolName>`).

### 2.3 Repository Layout & Definition of `src/`

Everything that is part of the shipped **mesharet** application — regardless of language (C++, JavaScript, CSS, XML, Markdown prompts, icons/fonts, `.rc`/manifests, packaging metadata, or end-user installation scripts) — lives under **`src/`**. Everything outside `src/` is build system, developer/CI tooling, automated tests, or documentation:

* **`src/`** — **All shipped application inputs** (compiled into or packaged with Mesharet):
  * `src/app/` — Thin executable composition roots (`mainGui.cpp`, `mainCli.cpp`) producing `mesharet` and `mesharet-cli`.
  * `src/assets/` — Bundled visual & typographic assets (`kategory.svg`, `kategory.png`, `favicon.ico`, future `fonts/*.ttf`).
  * `src/core/` — Platform-independent C++23 static library (`mesharetCore`).
  * `src/platform/` — OS/hardware interfaces, factories, and platform adapters (`src/platform/windows/`, `src/platform/linux/` including `gnomeExtension/`, `packaging/`, and end-user `scripts/`, future `src/platform/android/`).
  * `src/prompts/` — Human-readable Markdown system prompts embedded into `mesharetCore` at build time.
* **Outside `src/` (never shipped as application source):**
  * `buildSystem/` — Build, release, packaging, and signing automation (`buildSystem/cmake/` CMake helpers and Python 3 standard-library-only scripts: `bumpVersion.py`, `packageDist.py`, `signWindows.py` — never end-user target-machine scripts).
  * `docs/` — Public documentation, manuals, and project records (`docs/CHANGELOG.md`, `docs/TODO.md`, `docs/THANKS`, `docs/DECISIONS.md`, `docs/SECURITY.md`, `docs/manual.md`, `docs/linuxSetup.md`, `docs/mainIdeaSpecification.md`).
  * `tests/` — Automated C++ (`CTest`) and Python (`unittest`) test suites.
  * `.github/` — CI/CD workflows.

**Placement Rule for New Files:** When adding any new file, place it under `src/` if and only if it is compiled into, embedded in, or packaged/shipped with the application; place build, release, packaging, and signing tooling in `buildSystem/` (with CMake modules under `buildSystem/cmake/`), tests in `tests/`, and documentation/records in `docs/`. Keep only files required by tools, CMake, Git, GitHub, AI agents, GNU standard conventions, or licensing (`CMakeLists.txt`, `CMakePresets.json`, dotfiles, `AGENTS.md`, `GEMINI.md`, `COPYING`, `README.md`, `INSTALL`, `AUTHORS`, `NEWS`, `ChangeLog`, `THIRD_PARTY_LICENSES.md`) in the repository root.

---

## 3. Code Style & Naming Conventions

* **Indentation & Static Analysis:** Exactly **4 spaces** everywhere. No tabs — **except** files whose established standard strictly requires tabs: `Makefile` and GNU `ChangeLog` (enforced via `.editorconfig`). C++ formatting is enforced via `.clang-format` (`BasedOnStyle: LLVM`, `Standard: Latest`, `ColumnLimit: 100`, `PointerAlignment: Left`), and C++23 checks plus CamelCase identifier naming are enforced via `.clang-tidy` (with `CMAKE_EXPORT_COMPILE_COMMANDS ON`).
* **Multi-line SGML / XML / HTML / SVG / Markdown Comments (`<!-- ... -->`):** When a `<!-- ... -->` comment spans multiple lines, indent the comment body by **4 spaces** relative to the opening `<!--` and closing `-->` tags.
* **SVG & XML Whitespace Rule:** Do not use `xml:space="preserve"` in SVGs or general XML files so clean 4-space indentation can be applied consistently, unless a specific protocol strictly requires whitespace preservation.
* **Header Guards:** Always use `#pragma once` in C++ headers.
* **Cross-Language CamelCase:** The following rules apply across C++, scripts, CMake, Makefiles, and custom environment variables:
  * **`UpperCamelCase`:** All type-like identifiers — classes, `struct`, `enum class`, `concept`, `using` type aliases, template type parameters (`typename ValueType`), and interfaces (e.g., `INotifier`).
  * **`lowerCamelCase`:** All other identifiers — functions, methods, variables, parameters, class members (no `m_` or `_` prefixes/suffixes), `constexpr` constants, `enum class` values, namespaces (`mesharet::core`, `mesharet::platform`), source/header filenames (`.hpp`, `.cpp`, e.g., `greeting.hpp`, `windowsNotifier.cpp`), and custom CMake targets/variables (e.g., `mesharetCore`, `mesharetBuildTests`).
* **Explicit Technical Exceptions:**
  1. Established and OS environment variables (`KATEGORY_TEMPORARY`, `APPDATA`, `LOCALAPPDATA`, `HOME`, `XDG_CONFIG_HOME`, `DISPLAY`, `WAYLAND_DISPLAY`).
  2. Built-in CMake filenames and variables (`CMakeLists.txt`, `CMakePresets.json`, `CMAKE_*`, `WIN32`, `UNIX`).
  3. C++ standard library (`std::*`), Win32 API (`MessageBoxW`, `SetConsoleOutputCP`, `CP_UTF8`), and compiler macros (`_WIN32`, `__linux__`).
  4. Hyphenated executable names (`mesharet-cli`), CLI flags (`--help`, `--version`), and release deliverable filenames.
  5. Standard documentation, GNU, and license files (`AGENTS.md`, `COPYING`, `README.md`, `INSTALL`, `AUTHORS`, `NEWS`, `ChangeLog`, `THIRD_PARTY_LICENSES.md`, `docs/CHANGELOG.md`, `docs/TODO.md`, `docs/THANKS`, `docs/DECISIONS.md`, `docs/SECURITY.md`).

---

## 4. Tech Stack, Architecture & Testing

* **Architectural Quality Axiom (Decoupling & Single Source of Truth):**
  * **Degree of Decoupling:** A primary quality measure for Mesharet is how localized changes are. Software is well-structured when a bug fix or feature addition can be made quickly by touching only very few source files; it is poorly structured when a small logical change forces edits across many files or platform adapters. Whenever evaluating architectural alternatives, explicitly weigh how well each option improves decoupling.
  * **Single Source of Truth (Corollary):** Never duplicate domain or UI-specification data (such as mode definitions, HUD controls, menu structures, or application metadata) across multiple modules or platforms. Every piece of information must have one authoritative owner in `src/core/`, with platform adapters consuming it rather than hardcoding parallel copies.
* **Language Standard:** C++23 (`CMAKE_CXX_STANDARD 23`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`).
* **Build System:** Target-based CMake (>= 3.25) with **Ninja** and `CMakePresets.json` (version 6).
* **Compilers:**
  * **Windows:** MSVC (Visual Studio 2022 17.7+ / Build Tools) with `/utf-8`.
  * **Linux / WSL:** GCC >= 14 (`g++`); Debian 13+ toolchain & WSL2 quick reference (including `zenity` and `at-spi2-core` for clean GTK 4 dialogs) is documented in `docs/linuxSetup.md`.
* **Layered Architecture & Target Platforms:**
  * `src/core/` (`mesharetCore` static library): 100% platform-independent C++23 (`std::expected`, `std::println`) with zero desktop/OS/UI assumptions — designed to be shared directly across **Windows 11**, **Linux Desktop (Wayland/GNOME, extensible to other compositors)**, **Linux CLI / future Bash extension (terminal-only hosts)**, and a **planned Android port (keyboard extension / `InputMethodService` via Android NDK)**. All future architectural decisions in `src/core/` must preserve Android NDK portability.
  * `src/platform/`: OS-specific adapters behind C++23 interfaces (`src/platform/windows/`, `src/platform/linux/`, future `src/platform/android/`).
    * **Linux Wayland GNOME:** Compositor-independent `evdev` + `/dev/uinput` Stage-1 pass-through proxy, `libcurl` HTTPS client, and `sd-bus` Session D-Bus service (`de.kategory.Mesharet`), paired with a thin GNOME Shell extension (`src/platform/linux/gnomeExtension/mesharet@kategory.de/`) for the top-bar tray icon, non-focus-stealing Mini-HUD, Wayland clipboard, and focus-change tracking.
  * `src/app/`: Two desktop/CLI entry points sharing `mesharetCore` and `mesharetPlatform`:
    * `mesharet` — GUI/background daemon entry point (`/SUBSYSTEM:WINDOWS` on Windows; Wayland/GNOME Session D-Bus daemon with headless `stdout` fallback on Linux).
    * `mesharet-cli` — Console entry point (`/SUBSYSTEM:CONSOLE` on Windows; `stdout` on Linux; foundation for the future Bash/terminal-only extension).
* **Testing:** **CTest** is the standard test runner (`tests/`). Every core module must be covered by automated unit tests runnable via `ctest --preset <preset>`.
* **Python Scripting Policy (OS-Independent Tooling):**
  * Use **Python 3** for OS-independent repository, build-helper, and release scripts (e.g., `buildSystem/bumpVersion.py`).
  * **Standard Library Only:** Python scripts must rely exclusively on the Python standard library — never require external PyPI packages, `requirements.txt`, or `pip install`.
  * **Optional Build Dependency (Intentional):** Python must always be discovered as an optional, `QUIET` component in `CMakeLists.txt` (`find_package(Python3 COMPONENTS Interpreter QUIET)`). Normal compilation and C++ unit tests (`mesharet`, `mesharet-cli`, `testCore`) must succeed even if Python is not installed; only optional helper/release targets (`releasePatch`, `releaseMinor`, `releaseMajor`) and Python script tests are gated on `if(Python3_FOUND)`. Invoke Python with `-B` from CMake so no `__pycache__` is created in the source tree.

---

## 5. Design & Branding Guidelines (Kategory CI)

Adopted directly from **Sunshine** (Kategory corporate identity):

### 5.1 Typography (3-Tier Hierarchy)

1. **Default UI Font:** `"Atkinson Hyperlegible"` (bundled under `src/assets/fonts/*.ttf` once custom GUI windows are implemented; loaded process-privately on Windows without installation or admin privileges via Win32 GDI `AddFontResourceExW` with `FR_PRIVATE = 0x10`).
2. **Curated Font Selection (Settings):** Live switchable between four curated fonts:
   * `Atkinson Hyperlegible` (Default — maximum legibility & character distinction)
   * `Segoe UI` (Official Windows system font)
   * `Calibri` (Classic Microsoft Office font)
   * `Times New Roman` (Classic serif font; also used for manuals/PDFs)
3. **Monospace Font:** `'Consolas', 'Monaco', 'Menlo', 'Ubuntu Mono', 'source-code-pro', monospace` (primary: `"Consolas"`).

### 5.2 Color Palette (RGB / Hex)

All colors apply identically in Light and Dark mode:

* **Dark Gray (100%):** `87 / 86 / 86` (`#575656`) — Geometric elements, borders, dark surfaces
  * 80% Gray: `221 / 221 / 221` (`#DDDDDD`)
  * 60% Gray: `188 / 187 / 187` (`#BCBBBB`) — e.g., secondary/exit buttons
  * 40% Gray: `154 / 153 / 153` (`#9A9999`) — e.g., hover states, muted metadata
* **Red (100%):** `227 / 6 / 19` (`#E30613`) — High-priority accents
  * 80% Red: `254 / 201 / 204` (`#FEC9CC`)
  * 60% Red: `252 / 147 / 153` (`#FC9399`)
  * 40% Red: `251 / 93 / 102` (`#FB5D66`)
* **Accent Colors:**
  * Green: `0 / 234 / 0` (`#00EA00`)
  * Yellow: `252 / 228 / 0` (`#FCE400`)
  * Yellow Highlight: `#FFF3A8` — Soft marker highlight
  * Orange: `255 / 126 / 0` (`#FF7E00`)
  * Dark Orange: `196 / 77 / 0` (`#C44D00`) — High-contrast selection on yellow
  * Light Blue: `0 / 240 / 240` (`#00F0F0`)
  * Dark Blue: `25 / 118 / 225` (`#1976E1`) — Primary action buttons
  * Dark Blue Hover: `#1565C0`
* **Base Colors:**
  * White: `255 / 255 / 255` (`#FFFFFF`)
  * Black: `0 / 0 / 0` (`#000000`)

### 5.3 Kategory Logo & Window Icon

* Logo assets are stored in `src/assets/` (`kategory.svg`, `kategory.png`, `favicon.ico`).
* In GUI windows, the Kategory logo is displayed in the top-right corner (scaling proportionally with UI scaling) and used in the top-left corner as the window icon (favicon).

---

## 6. Project Management, Versioning & Release Workflow

### 6.1 `docs/TODO.md` (Task Management)

* Read `docs/TODO.md` to understand open and in-progress tasks.
* **Strict Rule:** AI agents must **NEVER** check off (`- [x]`) tasks in `docs/TODO.md` on their own. Checking off checkboxes is reserved exclusively for the developer after manual verification.
* On each release, the `## Done` section is rotated into `## [vX.Y.Z] - YYYY-MM-DD` (removing empty template subsections) and a fresh `## Done` section is created above it.

### 6.2 `docs/CHANGELOG.md` (Change Documentation)

* Maintained actively by AI agents. Record every implemented feature, fix, or structural change immediately under `## [Unreleased]` following [Keep a Changelog](https://keepachangelog.com/) categories (*Added*, *Changed*, *Fixed*).
* On each release, `## [Unreleased]` is rotated into `## [vX.Y.Z] - YYYY-MM-DD` with a fresh `## [Unreleased]` header above it.

### 6.3 `docs/DECISIONS.md` (Architecture Decision Records)

* Document significant architectural and design decisions in `docs/DECISIONS.md`, including evaluated alternatives and trade-offs, so reasoning remains traceable across sessions and machines.

### 6.4 Versioning & Delivery Concept

* **Single Source of Truth:** The semantic version (`X.Y.Z`) is defined in `CMakeLists.txt` via `project(mesharet VERSION X.Y.Z LANGUAGES CXX)`. CMake generates a `versionInfo.hpp` header in the external build directory containing the version, Git commit hash, and build timestamp.
* **Git Tags:** Releases synchronize `CMakeLists.txt`, `docs/CHANGELOG.md`, `NEWS`, `ChangeLog`, and `docs/TODO.md`, followed by a release commit (`Release vX.Y.Z`) and an annotated Git tag (`vX.Y.Z`).
* **Delivery Target Concept (adapted from Sunshine; concrete C++/CMake packaging TBD):**
  * Deliverables are written to `dist/` (`<KATEGORY_TEMPORARY>/mesharet/dist` when `KATEGORY_TEMPORARY` is set) following the two-file naming convention `<YYYY-MM-DDTHH.MM.SS> v<version> mesharet[-<customer>]-install.exe` and companion `<...>-install.pdf`.
  * **Mandatory License Bundling:** Every binary release package or installer must bundle both `COPYING` and `THIRD_PARTY_LICENSES.md`.
  * **Backward Compatibility & In-Place Updates:** Existing user configuration files must remain compatible across updates (with defensive defaults and on-the-fly migration). If an unavoidable breaking file-format change occurs, developers and AI agents must emit a prominent warning (`⚠️ WARNING: Breaking file format change to <filename>`) in conversation, `docs/CHANGELOG.md`, and `INSTALL`.

---

## 7. Licensing & Copyright Maintenance (`GPL-3.0-or-later`)

Mesharet is licensed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)**. All developers and AI agents must enforce the following rules on every change:

* **Standard File Header (`Copyright (C)` + SPDX License Identifier + Classic FSF Boilerplate):**
  Use `Copyright (C) <years> Jörg Kunze` (rather than `SPDX-FileCopyrightText:`) to fulfill US copyright law and international treaty notice requirements:
  ```cpp
  // Copyright (C) 2026 Jörg Kunze
  // SPDX-License-Identifier: GPL-3.0-or-later
  //
  // This file is part of Mesharet.
  //
  // Mesharet is free software: you can redistribute it and/or modify
  // it under the terms of the GNU General Public License as published by
  // the Free Software Foundation, either version 3 of the License, or
  // (at your option) any later version.
  //
  // Mesharet is distributed in the hope that it will be useful,
  // but WITHOUT ANY WARRANTY; without even the implied warranty of
  // MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  // GNU General Public License for more details.
  //
  // You should have received a copy of the GNU General Public License
  // along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.
  ```
* **New Files:** Every newly created file whose syntax allows comments (`.cpp`, `.hpp`, `.hpp.in`, `.rc`, `.js`, `.css`, `CMakeLists.txt`, `.sh`, `.md`, `.xml`, `.svg`, config files like `.gitignore`/`.editorconfig`, etc.) must automatically include the standard copyright + SPDX/GPLv3 header above with the current year, adapted to the file's comment syntax (keeping shebangs like `#!/usr/bin/env bash` or `<?xml ...?>` declarations on line 1, and indenting multi-line `<!-- ... -->` bodies by 4 spaces). Exclude only files whose syntax strictly forbids comments (e.g., `.json`), binary image assets (which are still covered by `GPL-3.0-or-later` at the repository level), and verbatim license texts (`COPYING`).
* **Modified Files:** Whenever modifying an existing file, check whether the current year is already covered by its `Copyright (C)` line:
  * If not, update the copyright years to include the current year.
  * Collapse consecutive years into hyphenated ranges (e.g., `2026-2029`) rather than comma-separated lists.
  * Keep non-consecutive years comma-separated (e.g., `2026, 2028`).
* **New Dependencies:** Whenever a new third-party library is added (e.g., via CMake `FetchContent` or system linkage), update `THIRD_PARTY_LICENSES.md` in the same change with its full copyright notice and license text/reference.

---

## 8. Standard GNU Files

Mesharet follows the GNU standard root-file conventions as closely as practical while preserving GitHub Markdown integration where beneficial. All developers and AI agents must keep these files accurate and up to date:

* **`COPYING`** — Verbatim official GNU General Public License v3.0 text. Must remain unmodified in the repository root and be bundled with every binary release/installer.
* **`README.md`** — Project overview, architecture summary, badges, and license/trademark notice (intentionally kept as `.md` rather than plain-text `README` for GitHub rendering). Links to `INSTALL` instead of duplicating build/install instructions.
* **`INSTALL`** — Plain-text file (no `.md` extension, ~78-column line width, readable via `less INSTALL` on headless terminals) serving as the **single source of truth** for building, testing, packaging, and installing Mesharet from source. Must be updated immediately whenever prerequisites, CMake presets, setup scripts, or packaging/install procedures change.
* **`AUTHORS`** — Plain-text list of contributors (with contact email addresses) who have contributed to Mesharet. Must be kept up to date as new contributors are added.
* **`NEWS`** — Plain-text file (no `.md` extension, reverse-chronological by release version, readable via `less NEWS`) serving as the **single source of truth for user-visible release highlights** and the primary source for GitHub Release notes (`.github/workflows/release.yml`). Write entries under `Unreleased` in clear, non-technical language from the **end-user point of view** (new features, behavior changes, notable fixes, configuration/compatibility notes — no internal source paths, class names, or build-system refactorings, which belong in `docs/CHANGELOG.md` / `ChangeLog`). On each release, `buildSystem/bumpVersion.py` rotates `Unreleased` into `Mesharet vX.Y.Z (YYYY-MM-DD)`.
* **`ChangeLog`** — Classic GNU plain-text developer log (capital `C` and `L`, no `.md` extension, **tab-indented** per GNU/Emacs `change-log-mode` standards with the copyright/GPLv3 notice at the **bottom** of the file). Updated **incrementally** on each release bump by `buildSystem/bumpVersion.py` (via `buildSystem/changeLog.py`), which prepends only the new commits since the previous release tag (`git log v<old>..HEAD`) along with a `Release vX.Y.Z.` marker and 3-tier file-list compression (`all files`, `dir/*`, top-level fallback) — never regenerating or overwriting older manually edited entries. Complements `docs/CHANGELOG.md` (which holds the curated technical narrative without needing to enumerate every touched file).
* **`docs/TODO.md`** — Project task list and roadmap (kept under `docs/` as Markdown, named `TODO.md` rather than `TASKS.md` to honor decades of GNU/OSS `TODO` file tradition and leverage the universally recognized `TODO` eye-catcher). Rotated on each release by `buildSystem/bumpVersion.py` (see Section 6.1).
* **`docs/THANKS`** — Plain-text GNU acknowledgments file (kept under `docs/`) recognizing testers, bug reporters, translators, and other supporters beyond direct code contributors listed in `AUTHORS`.
