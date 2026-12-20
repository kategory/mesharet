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

# mesharet / משרת

[![Version](https://img.shields.io/github/v/tag/kategory/mesharet?sort=semver&label=version&color=1976E1)](https://github.com/kategory/mesharet/tags)
[![CI](https://github.com/kategory/mesharet/actions/workflows/ci.yml/badge.svg)](https://github.com/kategory/mesharet/actions/workflows/ci.yml)
[![License: GPL v3+](https://img.shields.io/badge/license-GPL--3.0--or--later-575656)](COPYING)

> **About the name:** In the Hebrew Bible, **Joshua** (*Yehoshua*) is repeatedly referred to as the **Mesharet** (*מְשָׁרֵת*) of Moses (e.g., Exodus 24:13, 33:11; Joshua 1:1). Biblical Hebrew deliberately distinguishes between an *Eved* (servant/slave) and a *Mesharet*: the latter was a free, highly respected personal assistant, confidant, and "right hand" who supported Moses in leadership and eventually became his successor.
>
> In Modern Hebrew, **Mesharet** (**משרת**) — both as a noun and as a participle of *lesharet* ("to serve") — covers a broad everyday spectrum, from a personal attendant or **butler** ([Hebrew Wikipedia](https://he.wikipedia.org/wiki/%D7%9E%D7%A9%D7%A8%D7%AA)) to "someone who serves" or "fulfills a purpose" (*mesharet matara*). From the very same Hebrew root (**ש-ר-ת**) comes the Modern Hebrew word for a **computer server**: **Sharat** (**שרת**).

A lean, fast-starting, cross-platform dictation and text-processing tool written in modern **C++23**. See [docs/manual.md](docs/manual.md) for usage, modes, Command Line spoken cues, and configuration.

---

## Architecture Overview

All shipped application inputs (C++, GNOME Shell JS/CSS, embedded Markdown prompts, visual assets, packaging metadata, and end-user setup scripts) live under **`src/`**:

- **`src/core/` (`mesharetCore` static library):** 100% platform-independent C++23 business logic (shared across Windows, Linux Desktop, Linux CLI, and future Android NDK / Bash extensions).
- **`src/platform/`:** Minimal OS-specific adapters behind C++23 interfaces, separated into `src/platform/windows/` and `src/platform/linux/` (including `src/platform/linux/gnomeExtension/mesharet@kategory.de/` for GNOME Wayland and end-user setup scripts under `src/platform/linux/scripts/`).
- **`src/app/` — Two Entry Points:**
  - **`mesharet`:** Graphical/background dictation entry point (Win32 `/SUBSYSTEM:WINDOWS` on Windows; Wayland/GNOME Session D-Bus daemon with `evdev`/`uinput` Stage-1 proxy and headless `stdout` fallback on Linux).
  - **`mesharet-cli`:** Pure command-line entry point (`/SUBSYSTEM:CONSOLE` on Windows; `stdout` on Linux/WSL) for recording, transcribing, LLM testing, scripts, and headless environments.
- **`src/assets/` & `src/prompts/`:** Bundled visual assets (`kategory.svg`, `kategory.png`, `favicon.ico`) and build-time embedded Markdown system prompts.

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

## Packaging & Distribution

CMake `install(...)` and `CPack` generate ready-to-install deliverables in `dist/` (`<KATEGORY_TEMPORARY>/mesharet/dist` when `KATEGORY_TEMPORARY` is set, or `./dist` otherwise):

- **Windows:** `mesharet-<version>-windows-x64.zip` (portable) and `mesharet-<version>-windows-x64.msi` (WiX installer; requires WiX v5 via `dotnet tool install --global wix --version 5.0.2` and `wix extension add --global WixToolset.UI.wixext/5.0.2`). When Azure Trusted Signing is configured, `packageDist` automatically signs `mesharet.exe`, `mesharet-cli.exe`, and the `.msi`.
- **Linux:** `mesharet-<version>-linux-x64.tar.gz` (portable) and `mesharet_<version>_amd64.deb` (Debian package including the GNOME Shell extension, `.desktop` launcher, icon, and `/dev/uinput` udev rules).

```powershell
# Windows (builds Release, signs executables + MSI if configured, writes to dist/):
cmake --preset windowsRelease
cmake --build --preset windowsRelease --target packageDist
```

```bash
# Linux (builds Release, packages .tar.gz + .deb, writes to dist/):
cmake --preset linuxRelease
cmake --build --preset linuxRelease --target packageDist
```

---

## Release Versioning

Three CMake custom targets automate SemVer releases (`vX.Y.Z`) via [`buildSystem/bumpVersion.py`](buildSystem/bumpVersion.py):

- **`releasePatch`** — increments the patch version (`0.1.0` → `0.1.1`)
- **`releaseMinor`** — increments the minor version (`0.1.0` → `0.2.0`)
- **`releaseMajor`** — increments the major version (`0.1.0` → `1.0.0`)

Each target requires a clean Git working tree, runs `git pull --ff-only`, bumps `project(mesharet VERSION ...)` in `CMakeLists.txt`, rotates `## Done` in `docs/TASKS.md` (omitting empty subsections and recreating a clean `## Done` template) and `## [Unreleased]` in `CHANGELOG.md` into `## [vX.Y.Z] - YYYY-MM-DD`, commits the three release files (`Release vX.Y.Z`), creates an annotated tag (`vX.Y.Z`), and pushes both the branch and the tag to `origin`.

```powershell
# Example (or trigger directly from the CMake Tools sidebar):
cmake --build --preset windows --target releasePatch
```

---

## License

**Mesharet** is Free Software licensed under the **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)**. You are free to use, study, modify, and redistribute it under the terms of the GNU GPL.

- Full license text: [COPYING](COPYING)
- Third-party dependency attributions: [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md)

**Copyright year ranges:** Following FSF conventions, any hyphenated year range in copyright notices across this repository (for example, `2026-2028`) represents every inclusive year in that span.

**Cloud API transparency:** Cloud speech transcription and editorial LLM features require your own API key (for example, a Mistral API key) and send recorded audio or text directly to your configured provider.

### Brand & Trademark Notice

While the Mesharet/Kategory logo (`kategory.svg`) is licensed under GPL-3.0-or-later—so you are free to modify, recolor, and redistribute it—in accordance with Section 7(e) of the GPLv3, this license does not grant any trademark or trade name rights to use the Kategory name or logo to imply endorsement by, or affiliation with, Kategory GmbH & Co. KG.
