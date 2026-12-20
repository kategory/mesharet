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

# Linux & WSL2 Setup Quick Reference

Concise guide for setting up, building, and running **mesharet** (both `mesharet` Wayland/GNOME desktop app and `mesharet-cli`) on **Debian 13 ("trixie")** — natively on GNOME Wayland or via **WSL2** on Windows 11.

---

## 1. Install Required Packages (Debian 13+ / GCC 14+)

```bash
sudo apt update
sudo apt install -y \
    g++ cmake ninja-build git pkg-config \
    libcurl4-openssl-dev libsystemd-dev libglib2.0-bin \
    zenity at-spi2-core clang-format clang-tidy
```

* **`g++`** — GCC 14+ (required for C++23 `<print>` and `<expected>`).
* **`cmake`, `ninja-build`, `pkg-config`** — Build system and generator used by `CMakePresets.json`.
* **`libcurl4-openssl-dev`** — HTTPS client (`src/platform/linux/linuxHttpClient.cpp`) for Mistral STT & LLM API calls in both `mesharet` and `mesharet-cli`.
* **`libsystemd-dev`** — `sd-bus` Session D-Bus integration (`de.kategory.Mesharet`) between the C++ daemon and desktop shell bridges.
* **`libglib2.0-bin`** — Provides `glib-compile-schemas` for compiling the GNOME Shell extension GSettings schema.
* **`zenity` & `at-spi2-core`** — Fallback graphical dialogs (`LinuxNotifier`).
* **`clang-format` & `clang-tidy`** — Code formatting and static analysis tools.

---

## 2. Configure, Build & Test

Use the `linux` preset when `KATEGORY_TEMPORARY` is set (or `linuxLocal` if it is not set; append `Release` for optimized builds, e.g., `linuxRelease`):

```bash
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
```

---

## 3. One-Time Setup for Debian GNOME Wayland Desktop (`mesharet`)

Because Wayland intentionally blocks unprivileged applications from intercepting/injecting global keystrokes or positioning non-focus-stealing HUD windows, **mesharet** uses:
1. A **compositor-independent C++23 daemon** (`evdev` + `/dev/uinput` Stage-1 pass-through proxy) running as your **normal user** (not root).
2. A **thin GNOME Shell extension** (`mesharet@kategory.de`) providing the top-bar Kategory icon, non-focus-stealing draggable Mini-HUD, background Wayland clipboard, `<Ctrl><Shift>H` shortcut, and window-focus tracking.

### Step 3.1: Grant `/dev/uinput` & `input` Group Permissions (One-Time Root Step)

```bash
sudo ./src/platform/linux/scripts/setupLinuxPermissions.sh
```

This script:
* Installs `/etc/udev/rules.d/99-mesharet-uinput.rules` (`KERNEL=="uinput", MODE="0660", GROUP="input"`).
* Loads the `uinput` kernel module and configures `/etc/modules-load.d/mesharet-uinput.conf`.
* Adds your desktop user to the `input` group so `mesharet` can run without `sudo`.

### Step 3.2: Install the GNOME Shell Extension (Normal User, No `sudo`)

```bash
./src/platform/linux/scripts/installGnomeExtension.sh
```

### Step 3.3: Log Out & Log Back In Once, Then Enable the Extension

On GNOME Wayland, logging out and back in applies both the new `input` group membership and lets GNOME Shell discover the newly installed extension:

```bash
# Verify input permissions after re-login:
id | grep input
ls -l /dev/uinput

# Enable the Mesharet GNOME Shell bridge:
gnome-extensions enable mesharet@kategory.de
```

---

## 4. Run `mesharet` and `mesharet-cli`

Export your Mistral API key (for example in `~/.bashrc` or your session environment):

```bash
export MISTRAL_API_KEY="<your-mistral-api-key>"
```

Assuming the `linux` preset (adjust the path to `./build/linuxLocal/...` if using `linuxLocal`):

* **GNOME Wayland desktop mode** *(starts the tray daemon; press `Ctrl+Shift+H` to toggle listening)*:
  ```bash
  "$KATEGORY_TEMPORARY/mesharet/build/linux/mesharet"
  ```
* **CLI mode** *(works standalone without GNOME or root permissions)*:
  ```bash
  "$KATEGORY_TEMPORARY/mesharet/build/linux/mesharet-cli" --models
  "$KATEGORY_TEMPORARY/mesharet/build/linux/mesharet-cli" --record --mode copyedit
  "$KATEGORY_TEMPORARY/mesharet/build/linux/mesharet-cli" --test-llm "hallo welt das ist ein test"
  ```
* **Headless / terminal fallback** *(unsets display variables to verify headless fallback)*:
  ```bash
  env -u DISPLAY -u WAYLAND_DISPLAY "$KATEGORY_TEMPORARY/mesharet/build/linux/mesharet"
  ```

### Stage-1 Controls on Linux Wayland GNOME (Identical to Windows)

* **`Ctrl + Shift + H`** — Toggle between Stage 0 (Idle) and Stage 1 (Active Listening).
* **`hasSpeech == false`** — All keys (`Space`, `Enter`, `Tab`, `Backspace`, Arrows, normal typing) pass straight through 1:1.
* **`hasSpeech == true`** — `Space` (insert + trailing space), `Enter` / Numpad `Enter` (insert + Enter), `Shift + Enter` (insert + Shift+Enter), `Tab` (insert + Tab), `↑ ↓ ← →` (insert + Arrow), `Backspace` (discard buffered speech).
* **`Left Alt + V / C / E / T`** — Switch dictation mode on the fly (`Left Alt + A..Z` reserved; `Right Alt` / `AltGr`, `Alt+Tab`, and `Alt+F4` pass through untouched).
* **`Esc`** — Always exits Stage 1 back to Stage 0.

---

## 5. WSL2 Quick Start (Windows 11)

* **Enter Debian from PowerShell / Command Prompt:**
  ```powershell
  wsl -d Debian
  ```
* **Navigate to your Windows repository:**
  ```bash
  cd /mnt/c/<your-path>/mesharet
  ```
* **Configure `KATEGORY_TEMPORARY` on native Linux storage (recommended):**
  Add to `~/.bashrc`:
  ```bash
  export KATEGORY_TEMPORARY="$HOME/temporary/kategory"
  ```
  Then reload (`source ~/.bashrc`) and create the folder (`mkdir -p "$KATEGORY_TEMPORARY"`).

---

## 6. Static Analysis (Optional)

Run `clang-tidy` against the Linux build's `compile_commands.json`:

```bash
clang-tidy -p "$KATEGORY_TEMPORARY/mesharet/build/linux" --warnings-as-errors='*' src/platform/linux/linuxDesktopApp.cpp
```
