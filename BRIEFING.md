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

# Project Briefing: Cross-Platform C++23 Dictation Tool (Working Name: `mesharet`)

## 1. Vision & Architectural Principles

We are developing an ultra-lean, fast-starting dictation and text-processing tool in **modern C++23** that will eventually record audio in RAM, send it to an AI API (e.g., Gemini Flash / Mistral), and insert the resulting text as a universal keyboard replacement.

The architecture follows a strict separation of concerns:

1. **`core/` (Static library, ~80% of the logic):** 100% platform-independent C++23. Uses modern features such as `std::expected` for error handling and `std::println` for output. Will later house the state machine, configuration, audio logic, and API client.
2. **`platform/` (OS glue code):** Minimal OS-specific code, cleanly encapsulated behind C++23 interfaces (Windows adapter vs. Linux adapter).
3. **CLI-first capability:** The architecture must allow `core` to be used not only from a GUI / background daemon, but also as a pure **command-line tool** (`mesharet-cli`, e.g., for scripts, audio/text snippets, configuration queries, or headless servers/WSL).

## 2. Tech Stack & Build Setup

* **Language standard:** C++23 (`CMAKE_CXX_STANDARD 23`, `CMAKE_CXX_STANDARD_REQUIRED ON`, `CMAKE_CXX_EXTENSIONS OFF`)
* **Build system:** CMake (modern target-based CMake, >= 3.25) with **Ninja** as generator.
* **Compilers:**
  * **Windows:** MSVC (Visual Studio Build Tools, `/utf-8`)
  * **Linux / WSL:** GCC (GNU Compiler Collection, >= 14)
* **External Out-of-Source Builds:**
  When `KATEGORY_TEMPORARY` is set, no build artifacts or temporary files may ever be written inside the source tree (`<KATEGORY_TEMPORARY>/mesharet/build/<preset>`). When `KATEGORY_TEMPORARY` is not set, local fallback presets (`windowsLocal` / `linuxLocal`) build into `./build/<preset>` (ignored via `.gitignore`).

## 3. Milestone 1: "Hello World" in 3 Modes (Initial Task)

Implement the project skeleton and a runnable proof of concept. Do **not** integrate audio, HTTP, or AI libraries yet.

### Functional Requirements for Milestone 1:

1. **`core`** provides a simple function (`mesharet::core::getGreeting()`) returning `std::expected<std::string, std::string>` with the message `"Hello World from mesharet (C++23 Core)!"`.
2. A platform-independent interface (`mesharet::platform::INotifier`) abstracts output across **two entry points** and **three display modes**:
   * **Mode A – Command Line (`mesharet-cli` / Headless):** Always prints the message cleanly to `stdout` via `std::println` (compiled with `/SUBSYSTEM:CONSOLE` on Windows).
   * **Mode B – Windows GUI (`mesharet`):** Displays the message in a native Win32 MessageBox (`MessageBoxW` with OK button, compiled with `/SUBSYSTEM:WINDOWS` on Windows).
   * **Mode C – Linux GUI (`mesharet` on X11/Wayland):** Displays the message in a graphical MessageBox if `DISPLAY` or `WAYLAND_DISPLAY` is set (trying `zenity` / `kdialog` / `xmessage`, without failing the build on headless systems due to missing GUI headers, and automatically falling back to `stdout`).

### Expected Deliverables for Milestone 1:

1. Clean directory structure (`core/`, `platform/`, `platform/windows/`, `platform/linux/`, `src/`, `tests/`, `assets/`, `internal/`).
2. Minimal, well-commented `CMakeLists.txt` and `CMakePresets.json`.
3. Appropriate `.gitignore` (covering `build/`, `dist/`, `temp/`, and editor files).
4. Compilable C++23 source code for all modes and unit tests via `CTest`.
5. Concise build and test instructions for Windows (MSVC + Ninja) and Linux/WSL (GCC 14+ + Ninja) in `README.md`.
