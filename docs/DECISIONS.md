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

# mesharet – Architecture Decision Records (DECISIONS)

This document records significant architectural and design decisions for **mesharet**, including the alternatives considered and the rationale behind each choice.

---

## ADR-001: Dual Entry Points (`mesharet` and `mesharet-cli`) Instead of a Single Hybrid Binary

* **Date:** 2026-12-01
* **Status:** Accepted

### Context
`mesharet` must serve both as a desktop GUI / background dictation tool and as a scriptable command-line utility (`stdout`, pipes, headless servers, WSL). On Windows, every PE executable is linked against either `/SUBSYSTEM:WINDOWS` (no console window, detached `stdout`) or `/SUBSYSTEM:CONSOLE` (attached `stdout`, flashes a console window when launched from Explorer).

### Alternatives Considered
1. **Single `/SUBSYSTEM:CONSOLE` binary with `--cli` flag:** Works cleanly in terminals, but flashes an unwanted console window whenever launched via double-click or shortcut on Windows.
2. **Single `/SUBSYSTEM:WINDOWS` binary with `AttachConsole(ATTACH_PARENT_PROCESS)`:** Avoids the console flash in GUI mode, but breaks piping/redirection and causes interleaved prompts in PowerShell/cmd.
3. **Two thin entry-point executables (`mesharet` and `mesharet-cli`) sharing `mesharetCore` (Chosen):** Both executables link against the same static library `mesharetCore`. On Windows, `mesharet.exe` uses `/SUBSYSTEM:WINDOWS` and `mesharet-cli.exe` uses `/SUBSYSTEM:CONSOLE`.

### Decision
Provide two separate executables (`mesharet` and `mesharet-cli`) backed by the shared `mesharetCore` static library. This guarantees native Windows GUI behavior without console flashing while keeping `mesharet-cli` 100% standard-compliant for terminals, scripts, and headless Windows/Linux environments.

---

## ADR-002: OS-Standard User Configuration Paths and `KATEGORY_TEMPORARY` Out-of-Source Directories

* **Date:** 2026-12-01
* **Status:** Accepted

### Context
In the predecessor Python project `Sunshine`, developer settings lived under `~/.nala/` and runtime config under `%APPDATA%\Kategory\sunshine\`. For a public, cross-platform C++23 GitHub project (`mesharet`), configuration paths should follow OS conventions, while build/dist/temp artifacts must stay out of synced project folders whenever `KATEGORY_TEMPORARY` is set.

### Decision
1. **User Configuration:** Use `%APPDATA%\mesharet\` on Windows and `$XDG_CONFIG_HOME/mesharet/` (fallback `~/.config/mesharet/`) on Linux.
2. **Artifacts (`build`, `dist`, `temp`):** Use `<KATEGORY_TEMPORARY>/mesharet/{build,dist,temp}` when `KATEGORY_TEMPORARY` is defined, and fall back to local `./build`, `./dist`, and OS temp / `./temp` (all listed in `.gitignore`) otherwise. Provide matching `CMakePresets.json` pairs (`windows`/`linux` and `windowsLocal`/`linuxLocal`).

---

## ADR-003: Windows Stage-1-Only Keyboard Hook (`WH_KEYBOARD_LL`) with Async `PostMessageW` + `SendInput` and Non-Focus-Stealing Mini-HUD

* **Date:** 2026-12-09
* **Status:** Accepted

### Context
Per `docs/mainIdeaSpecification.md`, Mesharet uses a 2-Stage Model: in **Stage 0 (Idle)** all keyboard shortcuts and applications must behave 100% normally; in **Stage 1 (Active Listening)** specific control keys (`Enter`, `Shift+Enter`, `Space`, `Tab`, `Backspace`, `Esc`) trigger text insertion into whichever external input field currently holds focus, without ever stealing focus or interfering with OS shortcuts (`Alt+Tab`, `Alt+F4`, `Ctrl`/`Win` combos).

### Alternatives Considered
1. **Global `RegisterHotKey` for `Enter`/`Space`/`Tab`:** Cannot distinguish key-up swallowing cleanly, does not support flexible modifier filtering, and fails if another app registers the key.
2. **Always-on `WH_KEYBOARD_LL` with synchronous `SendInput` inside the hook callback:** Adds hook overhead during idle work and risks Windows silently unhooking the process due to `LowLevelHooksTimeout` or nested input re-entrancy.
3. **Stage-1-only `WH_KEYBOARD_LL` + `PostMessageW` dispatch + `SendInput` (`KEYEVENTF_UNICODE`) + `WS_EX_NOACTIVATE` Mini-HUD (Chosen):**
   * In Stage 0, only `RegisterHotKey` (`Ctrl+Shift+H`) is active; no keyboard hook is installed.
   * Entering Stage 1 installs `WH_KEYBOARD_LL` and shows a `WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW` Mini-HUD (returning `MA_NOACTIVATE` on `WM_MOUSEACTIVATE`).
   * The hook ignores `LLKHF_INJECTED` events and our custom `dwExtraInfo` tag, passes through any chord involving `Ctrl`/`Alt`/`Win` as well as all normal typing keys, swallows matching key-up/auto-repeat events, and posts control-key actions asynchronously via `PostMessageW` so the hook returns in microseconds.
   * Exiting Stage 1 (`Esc`, `Ctrl+Shift+H`, HUD stop button, or tray menu) immediately uninstalls `WH_KEYBOARD_LL` and hides the Mini-HUD.

### Decision
Adopt the Stage-1-only `WH_KEYBOARD_LL` + asynchronous `PostMessageW` + non-focus-stealing `WS_EX_NOACTIVATE` Mini-HUD design on Windows, backed by the platform-independent `mesharet::core::InteractionController` state machine in `core/`.

---

## ADR-004: Windows Hybrid Text Injection (1st Unicode Char + Atomic Clipboard Paste) Instead of Pure `KEYEVENTF_UNICODE` or Pure `Ctrl+V`

* **Date:** 2026-12-10
* **Status:** Accepted

### Context
Real-world testing across Windows 11 Notepad and spreadsheet workflows revealed failure modes in both pure approaches:
1. **Pure `SendInput(KEYEVENTF_UNICODE)` burst:** In Windows 11 Notepad (WinUI 3 / Text Services Framework), bursting 19 Unicode chars caused `VK_PACKET` slot coalescing (`"Hello ttttttttttttt"` / `"Hello               "`) and out-of-order `\r\n` delivery. Pacing *every* character by ~15 ms would make a 250-character dictation take ~3.75 seconds and still trigger IDE auto-closing brackets.
2. **Pure `Ctrl+V` clipboard paste:** Pastes atomically into Notepad, but leaves spreadsheet cells (Excel, LibreOffice Calc, Google Sheets) in **cell-selection mode** instead of **cell-edit mode**. Consequently, pressing `Space` followed by manual typing overwrites the cell, and in Google Sheets pressing `Enter` on a non-editing selected cell opens edit mode instead of jumping to the next row.

### Decision
Use a **non-blocking hybrid injection pipeline** on Windows driven by Win32 timers (`SetTimer`, never `Sleep` on the hook thread):
1. **First Unicode code point via `SendInput(KEYEVENTF_UNICODE)`:** Sends only 1 character (completely immune to Windows 11's multi-character `VK_PACKET` overwrite bug) after releasing held `Shift`/`Alt`. This automatically opens active cell-edit mode in Excel, LibreOffice Calc, and Google Sheets with zero app-specific detection.
2. **~25 ms settle pause:** Gives browser-based / rich editors (e.g., Google Sheets) time to initialize their cell editor cleanly.
3. **Remaining text via atomic `CF_UNICODETEXT` + `Ctrl+V`:** Instant regardless of dictation length (10 or 1,000 characters), immune to IDE auto-bracket corruption, preserves the user's prior plain-text clipboard across bursts, and sets Windows 10/11 exclusion formats (`ExcludeClipboardContentFromMonitorProcessing`, `CanIncludeInClipboardHistory = 0`, `CanUploadToCloudClipboard = 0`) so temporary pastes never pollute `Win+V` Clipboard History or Cloud Clipboard.
4. **~45 ms settle pause + follow-up commit key (`Enter`, `Shift+Enter`, `Tab`, or extended `Arrow` keys):** Ensures the paste finishes before the commit key fires.
5. **~300 ms delayed clipboard restoration:** Restores the snapshotted plain-text clipboard only if `GetClipboardSequenceNumber()` confirms the user did not copy anything else in the meantime.

---

## ADR-005: Behavioral Isomorphism Across Platforms & Deterministic Spacing (No Context Reading)

* **Date:** 2026-12-10
* **Status:** Accepted

### Context
Mesharet targets **Windows 11**, **Linux (Wayland GUI)**, and **Linux CLI / Bash Extension**, each requiring fundamentally different low-level OS integration (`SendInput`/Win32 hooks vs. `uinput`/Wayland portals vs. Readline/ZLE). Allowing platform- or app-specific behavioral branches (such as `if (Google Sheets)` or cursor-context heuristics via UIA/AT-SPI) would fracture muscle memory and break on Wayland/SSH/code editors.

### Decision
1. **Behavioral Isomorphism:** User-visible behavior—2-Stage transitions, `hasSpeech` passthrough semantics, commit keys (`Space`, main & Numpad `Enter`, `Shift+Enter`, `Tab`, `↑ ↓ ← →`, `Backspace`, `Esc`), and mouse/focus safety-net rules—must remain identical across all platforms.
2. **Clean `core/` vs. `platform/` boundary:** All interaction state transitions live in platform-independent `mesharet::core::InteractionController`, emitting abstract intents consumed by thin OS adapters in `platform/`.
3. **Deterministic Spacing:** Mesharet never inspects characters around the cursor and never prepends a leading space. `Space` appends exactly one trailing space; all other commit keys append none; manual typing (`hasSpeech == false`) passes through 1:1.
4. **Deferred Pure-Mouse Controls:** Dedicated mouse-button commit triggers (Mouse 4/5, Unix middle click) are deferred to the backlog so left-clicks remain completely unintercepted and Wayland-compatible.

---

## ADR-006: In-RAM `miniaudio` Capture + Pre-Roll VAD, Async FIFO Mistral Pipeline & Pinned `FetchContent` Dependencies

* **Date:** 2026-12-11
* **Status:** Accepted

### Context
Moving from Milestone 2's simulated-speech prototype to live end-to-end dictation requires:
1. Capturing microphone audio strictly in RAM (zero disk writes) on both Windows and Linux while preserving `hasSpeech == false` free-typing semantics without manual trigger hotkeys (`F9` / `Alt+S`).
2. Calling Mistral's batch transcription (`standardTranscription`) and revision LLM (`standardRevision`) over HTTPS without ever blocking Windows' `WH_KEYBOARD_LL` hook thread or losing spoken utterances during focus changes.
3. Keeping external third-party headers out of the Git repository while guaranteeing deterministic, non-drifting builds.

### Alternatives Considered
1. **Vendoring third-party headers in Git vs. CMake `FetchContent` with pinned release URLs:** Committing external libraries bloats the repository; unpinned `FetchContent` (`main`/`latest`) risks surprise breakages. Pinning exact release archives (`nlohmann/json` `v3.12.0`, `miniaudio` `0.11.26`) inside `<KATEGORY_TEMPORARY>/mesharet/build/<preset>/_deps` keeps the repository clean and upgrades strictly intentional.
2. **Pulling `libcurl` + OpenSSL on Windows vs. OS-native `WinHTTP` behind `core::IHttpClient`:** `WinHTTP` ships with Windows (TLS 1.3 + system proxy support, zero extra DLLs/vcpkg setup) while `core::MistralClient` stays 100% platform-independent and unit-testable via a mock `IHttpClient`.
3. **Always running the revision LLM vs. mode-controlled pipeline (`Raw` = STT only, `Proofread` = STT + LLM with `reasoning_effort: "none"`):** Skipping the LLM in `R - Raw` provides a fast baseline and side-by-side latency/quality comparison against `P - Proofread`. Disabling reasoning (`"none"`) prevents reasoning-trace latency spikes in live dictation.

### Decision
1. Centralize model identifiers, API base URL, `reasoning_effort`, and mode prompts in `core/aiConfig.{hpp,cpp}` (future foundation for per-mode overrides in `%APPDATA%\mesharet\config.json` and ad-hoc spoken session prompts).
2. Capture 16 kHz mono 16-bit PCM audio strictly in RAM via `miniaudio` (`platform/miniaudioCapture.*`) feeding `core/vadAudioBuffer.*` (450 ms pre-roll ring buffer, RMS VAD, 300 ms typing-click suppression gate) and encode RIFF/WAVE in RAM via `core/wavEncoder.*`.
3. Execute Mistral HTTPS calls on a dedicated FIFO background worker thread (`platform/windows/windowsDesktopApp.cpp`) using `WinHTTP` (`platform/windows/windowsHttpClient.*`). Completed results check a monotonic target generation counter and current foreground window before injecting—automatically routing stale or interrupted utterances to the clipboard instead of typing into the wrong window.

---

## ADR-007: Four-Mode Model-Pair Registry, Embedded Markdown Prompts (`prompts/*.md`) & Compact HUD Mode Buttons (`V C E T`)

* **Date:** 2026-12-17
* **Status:** Accepted

### Context
Real-world dictation testing showed that separating `Proofread` and `Copy Edit` was too narrow and hard to explain, whereas longer editorial and command-line system prompts became cumbersome to read and maintain as C++ string literals. Meanwhile, displaying full mode labels (`P - Proofread`, `C - Copy Edit`) on the Mini-HUD consumed excessive horizontal width and forced multi-click cycling.

### Decision
1. **Four Built-In Modes (`DictationMode`):** Consolidate to `Verbatim` (`V`, STT only, no LLM), `Copy Edit` (`C`, default — spelling/capitalization/punctuation/grammar + duplicate/obvious-filler removal preserving voice & formality), `Editorial` (`E` — substantive rewriting, inline spoken meta-instructions, and fact-checking), and `Command Line` (`T` — Linux Bash syntax only, `Enter` held back).
2. **Per-Mode `ModelPair` & Data-Driven Registry (`core/aiConfig.{hpp,cpp}`):** Every mode carries its own `ModelPair` (`transcriptionCatalogId`, `revisionCatalogId`, plus resolved provider identifiers and `reasoningEffort`) inside `PipelineConfig::modes` (`std::vector<ModeProfile>`), pairing `standardTranscription` with `standardRevision` (`reasoning_effort: "none"`) for `Copy Edit` & `Command Line` and `editorialRevision` (`reasoning_effort: "low"`) for `Editorial`. This structure directly supports future per-mode `config.json` overrides and user-defined custom modes.
3. **Human-Readable Markdown Prompts (`prompts/*.md`) Embedded at Build Time:** Author system prompts as formatted Markdown files (`prompts/copyEdit.md`, `prompts/editorial.md`, `prompts/commandLine.md`) and embed them via pure CMake (`cmake/embedPrompts.cmake`) into `${CMAKE_BINARY_DIR}/generated/core/embeddedPrompts.hpp` (stripping each file's leading SPDX/GPL HTML comment block so license headers stay in source control without spending LLM tokens). Binaries remain self-contained and rebuild automatically when any prompt `.md` changes.
4. **Compact HUD Mode Buttons (`V` `C` `E` `T`) with Hover Tooltips:** Both Windows (`WindowsMiniHud` using non-focus-stealing Win32 `TOOLTIPS_CLASSW`) and GNOME Shell (`extension.js` using a non-focus-stealing `St.Label` tooltip) expose direct single-click `V C E T` buttons with full descriptive tooltips on mouse hover.

---

## ADR-008: Voxtral `context_bias` (Repeated Multipart Fields) & Configurable Transcription `language`

* **Date:** 2026-12-17
* **Status:** Accepted

### Context
Short, low-context utterances in `Command Line` mode (such as `"ls"` or `"-la"`) are prone to language misdetection and token mishearing under unconstrained automatic STT. Meanwhile, bilingual users switch between languages (e.g., German and English) across modes or sessions.

### Decision
1. **Per-Mode & Global `context_bias`:** Pass Voxtral `context_bias` terms as separate repeated multipart form fields (`context_bias=...`, deduplicated and capped at Mistral's 100-term limit), with a built-in Linux Bash vocabulary on `Command Line` mode.
2. **Configurable `language` (Default `"auto"`):** Support an optional ISO 639-1 `transcriptionLanguage` setting in `config.json` (and per-mode / CLI overrides), defaulting to `"auto"` (omitting the `language` field so Voxtral auto-detects unless pinned by the user).

---

## ADR-007: Linux Wayland GNOME Architecture (`evdev`/`uinput` + `sd-bus` Daemon + Thin GNOME Shell Extension + `libcurl`)

* **Date:** 2026-12-14
* **Status:** Accepted

### Context
Delivering full Behavioral Isomorphism (ADR-005) on **Debian 13 + GNOME 48 (Mutter Wayland)** requires five capabilities that Wayland deliberately restricts for unprivileged client windows:
1. Stage-1 conditional key interception (`Space`, `Enter`, `Shift+Enter`, `Tab`, `Backspace`, `Arrows`, `Esc`, and reserved `Left Alt + A..Z`) only when `hasSpeech == true`, while passing everything else through 1:1 with zero latency and zero interception in Stage 0.
2. Layout-independent UTF-8 text injection into every application (LibreOffice Calc, browsers, email, terminals) without losing focus.
3. A top-bar tray icon and a non-focus-stealing, always-on-top, freely draggable Mini-HUD.
4. Background Wayland clipboard read/write/restore without focus theft.
5. Active-window focus-change detection for the same-window click vs. cross-window switch safety net.

Inspection of Mutter 48 on Debian 13 confirms it exposes neither `zwlr_layer_shell_v1`, `zwlr_data_control_manager_v1` / `ext_data_control_manager_v1`, `zwp_virtual_keyboard_v1`, nor a built-in `org.kde.StatusNotifierWatcher`.

### Alternatives Considered
1. **Standalone GTK4 + AppIndicator + `wl-clipboard` (No GNOME Extension):** Cannot position a HUD or keep it always-on-top/non-focus-stealing on GNOME Wayland, cannot detect window switches, requires third-party AppIndicator extensions, and `wl-copy` flashes/steals focus on Mutter.
2. **Separate root `systemd` helper service for `evdev`/`uinput`:** Provides tighter user/input isolation, at the cost of extra IPC, packaging, and service lifecycle complexity for the initial desktop milestone.
3. **Compositor-independent C++23 daemon (`evdev`/`uinput` + `libcurl` + `sd-bus`) + thin GNOME 48 Shell Extension + one-time `udev`/`input` group permissions (Chosen):**
   * The C++23 `mesharet` daemon runs as the normal desktop user (preserving PipeWire/PulseAudio microphone access, Session D-Bus, and `~/.config/mesharet/`), requiring only a one-time root setup (`scripts/setupLinuxPermissions.sh`: udev rule for `/dev/uinput` + adding the user to the `input` group).
   * `LinuxInputProxy` (`evdev` + `/dev/uinput`) is 100% compositor-independent: zero keyboard grabbing in Stage 0; Stage-1-only `EVIOCGRAB` after waiting for currently held keys to release (preventing stuck modifiers in libinput), transparent forwarding to a virtual keyboard, passive non-grabbed mouse-click observation, and `Ctrl+V` / `Ctrl+Shift+V` (for terminals) + follow-up key injection.
   * `LinuxDbusBridge` (`sd-bus` / `libsystemd`) exports `de.kategory.Mesharet` on the Session D-Bus with single-instance enforcement and a clean ShellBridge callback contract so future KDE Plasma, Sway, or Hyprland UI bridges can plug into the exact same C++ daemon without changing `core/` or `LinuxInputProxy`.
   * The thin GNOME 48 Shell extension (`platform/linux/gnomeExtension/mesharet@kategory.de/`) provides the native top-bar Kategory indicator, non-focus-stealing draggable Kategory-styled Mini-HUD on `Main.layoutManager.uiGroup`, focus-free Wayland clipboard via `St.Clipboard`, `<Control><Shift>h` global shortcut, and `notify::focus-window` focus-change notifications.
   * `LinuxCurlHttpClient` (`libcurl`) implements `core::IHttpClient` for both `mesharet` and `mesharet-cli`.

### Decision
Adopt the split compositor-independent C++23 daemon (`evdev`/`uinput` + `sd-bus` + `libcurl`) paired with the thin GNOME 48 Shell extension and one-time `udev` + `input` group setup script.

---

## ADR-008: Future Platform Roadmap – Android Keyboard Extension (IME) & Linux Terminal-Only Bash Extension

* **Date:** 2026-12-14
* **Status:** Accepted (Architectural Guideline)

### Context
Beyond Windows 11 and Linux Wayland Desktop (GNOME), Mesharet is planned to expand to two additional environments:
1. **Android (Keyboard Extension / IME):** Running Mesharet as an Android `InputMethodService` keyboard extension so the same voice-first dictation, VAD buffering, Mistral transcription/revision modes, and deterministic spacing work across mobile apps.
2. **Linux Terminal-Only / Headless Hosts (Bash Extension):** Providing a shell integration (Readline/Bash extension, later Zsh) for machines without GNOME or any graphical desktop, building on `mesharet-cli`.

### Decision
Keep `mesharetCore` (`core/`) strictly pure C++23 with **zero** dependencies on Win32, X11, Wayland, D-Bus, GTK, or desktop window handles, and keep all network (`IHttpClient`), audio (`IAudioCapture`), and text-delivery mechanisms behind clean interfaces in `core/` / `platform/`:
1. **Android NDK readiness:** `core/` (`InteractionController`, `VadAudioBuffer`, `WavEncoder`, `MistralClient`, `PipelineConfig`) must remain directly compilable via Android NDK / JNI so a future `platform/android/` adapter can bridge Android `AudioRecord`/Oboe, `HttpURLConnection`/OkHttp (or `IHttpClient`), and `InputConnection.commitText()` without duplicating dictation logic.
2. **Bash/CLI readiness:** `mesharet-cli` already runs independently of GNOME/Wayland (using `mesharetCore`, `miniaudio`, and `libcurl`) so the deferred Bash extension can build cleanly on top of it later without requiring desktop dependencies.

---

## ADR-009: Python 3 (Standard Library Only, Optional in CMake) for Cross-Platform Repository & Release Scripts

* **Date:** 2026-12-16
* **Status:** Accepted

### Context
Mesharet requires OS-independent automation scripts (starting with `scripts/bumpVersion.py` for SemVer bumping, `TASKS.md`/`CHANGELOG.md` rotation, and Git tagging/pushing) that behave identically on Windows and Linux. At the same time, anyone downloading the source tree must be able to configure and compile `mesharet` and `mesharet-cli` without needing Python installed.

### Alternatives Considered
1. **Separate PowerShell (`.ps1`) and Bash (`.sh`) scripts:** Duplicates parsing and release logic across two languages and risks behavioral drift between Windows and Linux.
2. **Pure CMake `-P` scripting:** Verbose and fragile for structured Markdown rotation, subprocess error handling, and unit testing.
3. **Python 3 (Standard Library Only) + Optional `QUIET` CMake Discovery (Chosen):** Provides one clean, unit-testable implementation across Windows and Linux with zero `pip install` or virtual-environment setup, while keeping normal C++ builds completely free of any Python requirement.

### Decision
1. Use **Python 3** for all OS-independent repository and release scripts (e.g., `scripts/bumpVersion.py`).
2. Restrict all Python scripts strictly to the **Python standard library** — no third-party PyPI packages and no `pip install` step.
3. Keep Python strictly **optional** in `CMakeLists.txt` via `find_package(Python3 COMPONENTS Interpreter QUIET)` (not by accident, but as a permanent compatibility rule). Users without Python can still configure, compile, and run `mesharet`, `mesharet-cli`, and `testCore`; only the optional release targets (`releasePatch`, `releaseMinor`, `releaseMajor`) and Python script tests (`testBumpVersion`) are gated on `if(Python3_FOUND)`.

---

## ADR-010: 100% GPLv3 Coverage Across All Assets (`SVG`, `PNG`, `ICO`) with Trademark Separation

* **Date:** 2026-12-16
* **Status:** Accepted

### Context
To keep Mesharet 100% Free Software without any excluded repository components or licensing ambiguity, the project needed a clear policy for visual brand assets (`assets/kategory.svg`, `assets/kategory.png`, `assets/favicon.ico`).

### Decision
1. **100% `GPL-3.0-or-later` Coverage:** All project files—including visual assets such as SVG vector graphics (`assets/kategory.svg`) and raster images (`assets/kategory.png`, `assets/favicon.ico`)—are licensed under `GPL-3.0-or-later`. Text-based SVG files carry the standard SPDX + FSF GPLv3 comment header.
2. **Trademark & Trade-Name Separation (GPLv3 Section 7(e)):** As documented in `README.md`, licensing the logo files under `GPL-3.0-or-later` grants full freedom to modify, recolor, and redistribute those files, while **not** granting trademark or trade-name rights to use the Kategory name or logo to imply endorsement by, or affiliation with, Kategory GmbH & Co. KG.

---

## ADR-011: JSON User Configuration (`config.json`), Env-Var Override Precedence & Linux `0600` Permissions

* **Date:** 2026-12-16
* **Status:** Accepted

### Context
Users need a persistent, OS-standard place to store application configuration—starting with the Mistral API key—without requiring shell environment variables on every desktop launch, while still allowing temporary per-shell overrides during development or testing.

### Alternatives Considered
1. **INI, TOML, or YAML configuration files:** Would require adding a new parser dependency (or hand-rolling a parser) and introducing an additional configuration language into the repository.
2. **JSON (`config.json`) via existing `nlohmann/json` dependency (Chosen):** `nlohmann/json` (`v3.12.0`) is already fetched and linked into `mesharetCore` for Mistral REST API communication. Reusing JSON adds zero extra dependencies, avoids multiplying configuration languages, and naturally preserves unknown fields for forward/backward compatibility.

### Decision
1. **Format & Paths:** Store user configuration as pretty-printed JSON (`config.json`) in the OS-standard locations established in ADR-002: `%APPDATA%\mesharet\config.json` on Windows and `$XDG_CONFIG_HOME/mesharet/config.json` (fallback `~/.config/mesharet/config.json`) on Linux.
2. **Precedence (`MISTRAL_API_KEY` > `config.json`):** Both `MISTRAL_API_KEY` and `config.json` (`mistralApiKey`) are supported. When both are set, the `MISTRAL_API_KEY` environment variable takes precedence so users can keep their default API key in `config.json` and temporarily override it from a shell session.
3. **Linux File Permissions (`0600`):** On Linux/POSIX, `config.json` is created and updated with strict owner-only permissions (`0600`, via `open(..., O_CREAT | O_TRUNC, 0600)` + `fchmod(fd, 0600)`) so secrets such as the Mistral API key cannot be read by other local users.
4. **Tray Configuration UI:** Expose a `Configuration...` entry in the system tray / top-bar menu on both Windows and Linux (GNOME Shell via D-Bus `GetConfig` / `SetMistralApiKey`) that updates `config.json` and refreshes the active `MistralClient` without restarting `mesharet`.

---

## ADR-012: Unified `src/` Application Tree, `buildSystem/`, Lean Root & Removal of `internal/`

* **Date:** 2026-12-19 – 2026-12-20
* **Status:** Accepted

### Context
As Mesharet grew, the repository root accumulated separate top-level folders for C++ libraries (`core/`, `platform/`), entry points (`src/`), assets (`assets/`), embedded system prompts (`prompts/`), CMake helpers (`cmake/`), mixed developer/end-user scripts (`scripts/`), and project documentation (`DECISIONS.md`, `SECURITY.md`, `TASKS.md`). Meanwhile, `internal/` (carried over from closed-source Sunshine conventions to keep non-shipped files out of customer packages) remained unused because Mesharet is a public open-source GitHub repository where anything committed is public.

### Decision
1. **Unified `src/` Umbrella:** Define `src/` as **everything that is part of the shipped application, regardless of language** — containing `src/app/` (`mainGui.cpp`, `mainCli.cpp`), `src/assets/`, `src/core/`, `src/platform/` (including `linux/gnomeExtension/`, `linux/packaging/`, `linux/scripts/`, and `windows/packaging/`), and `src/prompts/`.
2. **Consolidated `buildSystem/` Directory:** Move shipped end-user Linux setup scripts (`installGnomeExtension.sh`, `setupLinuxPermissions.sh`) into `src/platform/linux/scripts/`, rename root `scripts/` to `buildSystem/` (avoiding any collision with `./build/` in `.gitignore` and `CMakePresets.json`), and move `cmake/` into `buildSystem/cmake/`.
3. **Lean Repository Root:** Move `DECISIONS.md`, `SECURITY.md`, and `TASKS.md` into `docs/`, keeping only tool/CMake/Git/GitHub/agent/licensing root files (`CMakeLists.txt`, `CMakePresets.json`, dotfiles, `AGENTS.md`, `GEMINI.md`, `README.md`, `CHANGELOG.md`, `AUTHORS`, `COPYING`, `THIRD_PARTY_LICENSES.md`) in the repository root.
4. **Include Hygiene:** Point `mesharetCore`'s `PUBLIC` include directory at `${CMAKE_SOURCE_DIR}/src` instead of `${CMAKE_SOURCE_DIR}` so all `#include "core/..."` and `#include "platform/..."` directives remain unchanged while keeping the repository root off the compiler include path.
5. **Remove `internal/`:** Delete the unused `internal/` directory and its rule in `AGENTS.md`.

---

## ADR-013: Platform-Independent Declarative UI View-Model (`src/core/uiSpec`) & JSON-over-D-Bus Contract

* **Date:** 2026-12-21
* **Status:** Accepted

### Context
HUD pills (`Mic`, `V`/`C`/`E`/`T`, `i`, `Esc`), tray context menu entries, and About metadata (`displayName`, `version`, `copyright`, `licenseUrl`) were previously hardcoded separately in `WindowsMiniHud`, `WindowsDesktopApp`, and the GNOME Shell extension (`extension.js`). Adding a new dictation mode or HUD control required parallel edits across multiple platform files, and `extension.js` had already drifted out of sync (`MESHARET_VERSION = '0.1.0'` vs. `0.3.2` in `CMakeLists.txt`).

### Alternatives Considered
1. **Build a cross-platform GUI toolkit abstraction in `src/core/`:** Rejected as over-engineered; `src/core/` must never assume pixel geometry, widget shapes, or desktop windowing (preserving Android NDK portability).
2. **Typed D-Bus struct arrays (`a(ssssbb)`) for Linux:** Rejected because `sd-bus` C code for nested variable-length arrays is verbose and breaks wire signatures whenever a field is added.
3. **Declarative View-Model in `src/core/uiSpec` + Semantic Tones/Size Hints + Generic `actionId` Dispatch + JSON over D-Bus (Chosen):**
   * `src/core/uiSpec.hpp/.cpp` builds `HudSnapshot`, `TrayMenuSpec`, `AboutInfoSpec`, and `DesktopUiSnapshot` using semantic tones (`neutral`, `muted`, `active`, `attention`, `urgent`, `processing`, `positive`, `stop`) and semantic size hints (`compact`, `standard`, `wide`) — zero RGB values and zero pixel dimensions in `src/core/`.
   * Every clickable HUD pill and tray menu item carries an opaque string `actionId` parsed centrally by `core::parseUiAction()`. Adding a new mode or action requires zero changes in platform HUD/menu renderers or D-Bus method signatures.
   * Windows consumes C++ structs directly; Linux serializes `DesktopUiSnapshot` and `AboutInfoSpec` to JSON (reusing `nlohmann/json` already linked into `mesharetCore`) over `GetUiSnapshot` / `UiSnapshotChanged` / `GetAboutInfo` and dispatches all clicks via `InvokeAction(actionId)`.

### Decision
Adopt the declarative UI View-Model in `src/core/uiSpec` for the Mini-HUD, tray context menu, and About metadata across Windows and Linux, keeping native rendering and styling details strictly in `src/platform/`.

---

## ADR-014: Two-Level C++23 Model Catalog (`src/core/modelCatalog`) & Auto-Generated `docs/models.md`

* **Date:** 2026-12-22
* **Status:** Accepted

### Context
Concrete provider model identifiers previously appeared in multiple places (`src/core/aiConfig.hpp`, `src/core/aiConfig.cpp`, `tests/testCore.cpp`, `docs/manual.md`, and `docs/DECISIONS.md`). Upgrading a provider model version required hunting down and updating string literals across code, tests, and documentation—violating the Single Source of Truth axiom in `AGENTS.md`.

### Alternatives Considered
1. **Keep provider strings in an external JSON/TOML/script file inside `src/`:** Rejected for built-in defaults because adding a scripting runtime or parsing a bundled file at startup adds complexity and Android NDK asset-packaging friction, whereas C++23 aggregate structs are type-checked, zero-overhead, and already self-contained inside `mesharetCore`. (External user overrides continue to use JSON in `config.json` per ADR-011.)
2. **Pure build-time template expansion (`manual.md.in` -> `dist/`):** Rejected because readers browsing `docs/manual.md` directly in Git or on GitHub would see raw placeholders instead of the actual catalog.
3. **Two-Level Indirection in C++23 (`src/core/modelCatalog.{hpp,cpp}`) + Auto-Generated `docs/models.md` (Chosen):**
   * **Level 1 (`src/core/modelCatalog.cpp`):** Sole authoritative table mapping Mesharet's internal catalog IDs (`standardTranscription`, `standardRevision`, `editorialRevision`) to concrete provider model strings and intrinsic defaults (`reasoningEffort`, `requiresApiKey`). Multiple catalog entries can share the same underlying provider model with different parameters.
   * **Level 2 (`src/core/aiConfig.cpp`):** Modes (`Verbatim`, `Copy Edit`, `Editorial`, `Command Line`, `Promptify`) reference only internal catalog IDs via `makeModelPairFromCatalog()`, never concrete provider strings.
   * **Documentation (`docs/models.md`):** Linked from `docs/manual.md` and generated deterministically (no volatile timestamps) by `mesharet-cli --write-models-md` via the `updateModelsDoc` CMake target. Verified against drift by the `testModelsDocUpToDate` CTest check and refreshed idempotently during `buildSystem/bumpVersion.py` only if changed.

### Decision
Adopt `src/core/modelCatalog.{hpp,cpp}` as the single source of truth for all concrete provider model identifiers, keep `docs/manual.md` and `docs/DECISIONS.md` free of concrete provider model names (while preserving historical release records in `docs/CHANGELOG.md`, `ChangeLog`, and `NEWS`), and maintain `docs/models.md` as a deterministic auto-generated reference verified by CTest.
