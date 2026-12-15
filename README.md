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

# mesharet

> **About the name:** In the Hebrew Bible, **Joshua** (*Yehoshua*) is repeatedly referred to as the **Mesharet** (*מְשָׁרֵת*) of Moses (e.g., Exodus 24:13, 33:11; Joshua 1:1). Biblical Hebrew deliberately distinguishes between an *Eved* (servant/slave) and a *Mesharet*: the latter was a free, highly respected personal assistant, confidant, and "right hand" who supported Moses in leadership and eventually became his successor.
>
> In Modern Hebrew, **Mesharet** (**משרת**) — both as a noun and as a participle of *lesharet* ("to serve") — covers a broad everyday spectrum, from a personal attendant or **butler** ([Hebrew Wikipedia](https://he.wikipedia.org/wiki/%D7%9E%D7%A9%D7%A8%D7%AA)) to "someone who serves" or "fulfills a purpose" (*mesharet matara*). From the very same Hebrew root (**ש-ר-ת**) comes the Modern Hebrew word for a **computer server**: **Sharat** (**שרת**).

A lean, fast-starting, cross-platform dictation and text-processing tool written in modern **C++23**.

---

## Architecture Overview

- **`core/` (`mesharetCore` static library):** 100% platform-independent C++23 business logic (shared across Windows, Linux Desktop, Linux CLI, and future Android NDK / Bash extensions).
- **`platform/`:** Minimal OS-specific adapters behind C++23 interfaces, separated into `platform/windows/` and `platform/linux/` (including `platform/linux/gnomeExtension/mesharet@kategory.org/` for GNOME Wayland).
- **Two Entry Points:**
  - **`mesharet`:** Graphical/background dictation entry point (Win32 `/SUBSYSTEM:WINDOWS` on Windows; Wayland/GNOME Session D-Bus daemon with `evdev`/`uinput` Stage-1 proxy and headless `stdout` fallback on Linux).
  - **`mesharet-cli`:** Pure command-line entry point (`/SUBSYSTEM:CONSOLE` on Windows; `stdout` on Linux/WSL) for recording, transcribing, LLM testing, scripts, and headless environments.

---

## Prerequisites

- **CMake** >= 3.25
- **Ninja** build system
- **Compiler:**
  - **Windows:** MSVC (Visual Studio 2022 17.7+ / Build Tools with C++23 support)
  - **Linux / WSL:** GCC >= 14 (`g++`)

---

## Building & Testing

This project uses `CMakePresets.json` (version 6) with out-of-source builds (`CMAKE_EXPORT_COMPILE_COMMANDS=ON` for `clangd` and `clang-tidy`):
- If `KATEGORY_TEMPORARY` is set, use `windows` / `windowsRelease` or `linux` / `linuxRelease` (builds into `<KATEGORY_TEMPORARY>/mesharet/build/<preset>`).
- Otherwise, use `windowsLocal` / `windowsLocalRelease` or `linuxLocal` / `linuxLocalRelease` (builds into `./build/<preset>`, ignored by Git).

### Windows (MSVC + Ninja)

Run from a **Developer PowerShell / Command Prompt for VS** (so `cl.exe` is on `PATH`):

```powershell
# With KATEGORY_TEMPORARY set:
cmake --preset windows
cmake --build --preset windows
ctest --preset windows

# Without KATEGORY_TEMPORARY (local fallback):
cmake --preset windowsLocal
cmake --build --preset windowsLocal
ctest --preset windowsLocal
```

Run the executables (adjust path if using `windowsLocal`):

```powershell
& "$env:KATEGORY_TEMPORARY\mesharet\build\windows\mesharet-cli.exe"
& "$env:KATEGORY_TEMPORARY\mesharet\build\windows\mesharet.exe"
```

### Linux / WSL (GCC 14+ + Ninja)

For a concise step-by-step Debian 13 GNOME Wayland & WSL2 setup guide (required packages including `pkg-config`, `libcurl4-openssl-dev`, `libsystemd-dev`, `libglib2.0-bin`, `zenity`, `at-spi2-core`, one-time `/dev/uinput` + `input` group permissions, and GNOME Shell extension installation), see [docs/linuxSetup.md](docs/linuxSetup.md).

```bash
# With KATEGORY_TEMPORARY set:
cmake --preset linux
cmake --build --preset linux
ctest --preset linux

# Without KATEGORY_TEMPORARY (local fallback):
cmake --preset linuxLocal
cmake --build --preset linuxLocal
ctest --preset linuxLocal
```

Run the executables (adjust path if using `linuxLocal`):

```bash
./build/linuxLocal/mesharet-cli
./build/linuxLocal/mesharet
```

---

## License

**Mesharet** is Free Software licensed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)**. You are free to use, study, modify, and redistribute it under the terms of the GNU GPL.

- Full license text: [COPYING](COPYING)
- Third-party dependency attributions: [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)

**Copyright year ranges:** Following FSF conventions, any hyphenated year range in copyright notices across this repository (for example, `2026-2028`) represents every inclusive year in that span.

**Cloud API transparency:** Cloud speech transcription and editorial LLM features require your own API key (for example, a Mistral API key) and send recorded audio or text directly to your configured provider.
