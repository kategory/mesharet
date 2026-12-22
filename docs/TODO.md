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

# Tasks

## Open

### Next Steps

- [ ] Consider writing a short installation guide vs. making the installer dialog self-explanatory (leaning toward a short guide)
- [ ] Consider briefly documenting how to set up a Mistral API key, including that pay-as-you-go with prepaid credits is supported
- [ ] Add a note clarifying that the Linux setup Markdown file is for users who want to compile the software from source
- [ ] Create a modified Kategory logo for Mesharet (and possibly also for Sunshine)
- [ ] Add Sunshine and Mesharet to the website
- [ ] Check: is there an API to fetch the current cost for the actual month for the Mistral API key? If yes, implement a small "cost so far this month" display in the tray menu and HUD.
- [ ] Model Selection
- [ ] Model comparison mode (e.g., transcribe with multiple models and insert both results into the text editor for comparison)
- [ ] In case of usage with space, handle the conundrum to distinguish between a manual insertion after a sentence or inside a sentence. So, for example, can we, how do we correctly place full stops or do uppercase writing at the beginning of the next sentence in case of these mixed manual/automatic modes?
- [ ] bash extension

### Ideas
- [ ] Generate man and textinfo pages for `mesharet` (Pandoc)
- [ ] Migrate to Android
- [ ] Allow static language selection
- [ ] Use realtime, e.g. voxtral-mini-transcribe-realtime-3-0
- [ ] Use (configurable) context bias for transcribe
- [ ] Use (configurable) prompt amendments for editorial LLM
- [ ] Make the threshold for detecting silence as opposed to speech configurable
- [ ] Configurable Double-Enter safety option (1st `Enter` inserts text only; 2nd `Enter` with empty speech buffer passes `Enter` through)
- [ ] Configurable `Esc` clipboard-rescue option (optionally still process buffered speech and save safely to clipboard when exiting Stage 1)
- [ ] Blocking mode option as an alternative to pipelining (pause microphone until the current utterance finishes processing and insertion)
- [ ] Custom user-defined dictation mode profiles & configurable keybindings (custom name, shortcut label, system prompt, model choice, `Enter` pass-through vs. insert-only, and global/mode hotkeys)
- [ ] Optional transcript history accessible from the tray menu
- [ ] Gear icon on the Mini-HUD to open settings directly
- [ ] Pure-mouse operation (optional commit bindings via extra mouse buttons `Mouse 4`/`Mouse 5` or Unix middle-click)

### Issues

### Features

## In Progress

## Done

### Issues

### Features
- [x] Spoken temporary prompts (valid until deactivation) (e.g., "From now on, please write in a more formal tone.")

## [v0.3.2] - 2026-12-20
- [x] Provide standard GNU files:
    - [x] COPYING
    - [x] README
    - [x] INSTALL
    - [x] AUTHORS
    - [x] NEWS
    - [x] ChangeLog
    - [x] TODO
    - [x] THANKS
- [x] Understand and maybe reorganize source tree.
- [x] Should we use GitHub Issues?
- [x] Should we enable a GitHub Security Policy and publish Security Advisories on GitHub?
- [x] Review missing items in the GitHub Community Standards (e.g., Code of Conduct, Pull Request template)
- [x] Should we enable the GitHub Dependency Graph?

## [v0.3.1] - 2026-12-18
- [x] Prompt API key if not yet provided
- [x] The installer should launch Mesharet right after installation and add it to autostart
- [x] Modes Proffread and higher should delete filler words like "um", "ah", "you know", "like", etc. and duplicate words like "the the", "and and", etc.
- [x] Modes:

| Mode Name (UI / Config) | Behavior in Mesharet |
| :--- | :--- |
| **`Verbatim`** *(or `Raw`)* | Unmodified raw transcript without editorial changes |
| **`Copyedit`** | Standard copyediting (grammar, style, and flow while preserving voice) |
| **`Editorial`** *(or `Substantive Edit`)* | Deep editorial revision including restructuring and fact-checking |
| **`Commandline`** | Generates valid bash/linux commands only |

- [x] Command line prompt: create valid bash/linux commands only
- [x] Merge Proofread and Copyendit
- [x] Preserve the speaker's original tone, voice, and level of formality. Keep casual or colloquial phrasing natural—do not make informal text sound stiff or overly formal.

## [v0.3.0] - 2026-12-17
- [x] Enable GitHub Actions CI/CD for Windows and Linux (Ninja + CTest): GitHub Releases
- [x] Rename kategory.org to kategory.de
- [x] Provide ready to install material for Windows and Linux
- [x] Make API_KEY configurable via `%APPDATA%\mesharet\config.json` / `~/.config/mesharet/config.json`
- [x] Systemtray icon shoud have an about (including license information) and display the Hebrew name "משרת"
- [x] GPL-3 the kategory.svg logo

## [v0.2.0] - 2026-12-16
- [x] CMake release bumping automatism
- [x] Commit translated `BRIEFING.md` to Git history and remove it afterwards
- [x] Upload to GitHub
- [x] Set license to GPL-3.0-or-later and add `LICENSE` file. Follow FSF guidelines for GPL-3.0-or-later compliance (e.g., `COPYING` file, `README.md` notice, etc.)
- [x] Fullstop should not apear, if it is not a sentence
- [x] First audio und LLM
- [x] Build and run `mesharet-cli` and `mesharet` executables on Windows and Linux/WSL, verifying that the "Hello World" message is displayed correctly in all three modes (CLI, Windows GUI, Linux GUI)
- [x] Set indentation to 4 in VS Code and add `.editorconfig` for cross-editor consistency
- [x] Learn to build project using CMakePresets.json (version 6) with Ninja generator on Windows (MSVC) and Linux/WSL (GCC 14+)
- [x] Milestone 1: C++23 project skeleton, dual entry points (`mesharet` & `mesharet-cli`), CMake/Ninja presets, and `CTest` verification
- [x] Audio recording in RAM (cross-platform capture backend)
- [x] AI API client integration (Gemini Flash / Mistral)
- [x] Universal keyboard text insertion (Windows SendInput / Linux X11 & Wayland)
- [x] Define C++/CMake release packaging workflow (`dist/` deliverables)

## Plan

### Where the Real Technical Risks Are

1. **Linux (Dimension 1): Compilation is easy; *Wayland* is the real boss fight later.**
   * Checking whether `CMake` + `GCC 14` compiles and how dialogs scale on Linux is very quick. In fact, on Windows 11 you don't even need a separate machine or heavy VM at first: **WSL2 includes WSLg**, which runs graphical Linux apps (both Wayland and X11) directly on your Windows 11 desktop.
   * However, the hardest Linux problem for `mesharet` will **not** be blurry fonts — it will be **Wayland's security model** for **Dimensions 3 & 4**. Unlike Windows (`SendInput`) and X11 (`XTest`), Wayland deliberately blocks apps from listening to global hotkeys or injecting keystrokes into other windows unless you go through `XDG Desktop Portal` (`GlobalShortcuts` / `RemoteDesktop`) or `/dev/uinput`.
2. **Text Insertion (Dimension 3) & Tray/Hotkey (Dimension 4) are tightly coupled — and surprisingly tricky in Excel & Google Sheets!**
   * Even on Windows, `SendInput` (`KEYEVENTF_UNICODE`) behaves very differently across apps:
     * **Excel & Google Sheets** treat `Enter` (next cell) vs. `Alt+Enter` (newline inside cell) differently, and fast keystroke bursts can trigger autocomplete popups or drop characters, whereas a temporary clipboard-paste (`Ctrl+V` while preserving the user's previous clipboard) behaves differently again.
     * **Focus trap:** If you test Dimension 3 by typing text into a `mesharet` window and clicking a button, `mesharet` itself holds the keyboard focus — which makes testing Excel/Sheets artificial. Text injection is best tested when triggered **while your cursor is already blinking inside Excel or Google Sheets** (i.e., via a global hotkey).
     * **`Win+H` caveat on Windows 11:** Microsoft reserves `Win+H` at the OS level for built-in Windows Voice Typing (`RegisterHotKey` rejects it). Intercepting `Win+H` requires a low-level keyboard hook (`WH_KEYBOARD_LL`), whereas a shortcut like `Ctrl+Shift+Space` or `Ctrl+Win+Space` works cleanly with standard `RegisterHotKey`. Discovering this early saves headaches.
3. **Audio in RAM + Mistral API (Dimension 2): Lowest architectural risk, highest `core/` share.**
   * You already know Mistral's transcription API well from `Sunshine`.
   * In C++, single-header **`miniaudio`** (MIT-0 / public domain, zero external dependencies) records microphone audio into a `std::vector<std::byte>` WAV buffer in RAM out of the box on **both** Windows (WASAPI) and Linux (PipeWire/PulseAudio/ALSA). And it can be tested 100% headlessly via `mesharet-cli`!

---

### Recommended Order of Steps

#### Step 1: Quick Linux Baseline Check (WSL2/WSLg + GitHub Actions CI) — *keep it short!*
Your gut feeling is right about one thing: **don't let the C++ build drift into MSVC-only habits.**
* Set up a lightweight Ubuntu 24.04 / Debian 13 environment (WSL2 with WSLg on your Windows 11 machine is enough to start, plus a 25-line GitHub Actions workflow that builds both MSVC and GCC 14 on every push).
* Verify Milestone 1 builds and runs there. **Stop there for Linux for now** — design and prove the UX on your main daily OS (Windows 11) before tackling Wayland portals.

#### Step 2: Thin Slice of Dimension 4 + Dimension 3 (Tray + Global Hotkey + Dummy Text Injection)
Before touching audio or HTTP, solve the **hardest desktop-integration problem** on Windows:
* Put `mesharet.exe` in the Windows System Tray (using your Kategory `favicon.ico`, with a small "Exit" menu).
* Register a global hotkey (and decide whether to use e.g. `Ctrl+Shift+Space` or a low-level hook for `Win+H`).
* When pressed, inject a static test string (including German umlauts `ÄÖÜß`, punctuation, and newlines) into the currently focused window.
* **Why second:** Within one milestone, you can click into **Chrome, Google Sheets, Excel, Word, and PowerShell**, press the hotkey, and immediately see where `SendInput` vs. clipboard-paste succeeds or fails in real life.

#### Step 3: Dimension 2 via `mesharet-cli` First, Then Wired Into the Tray App (Audio in RAM + Mistral)
* Implement OS config loading (`%APPDATA%\mesharet\config.json` / `~/.config/mesharet/config.json` for the Mistral API key), in-memory audio capture (`miniaudio`), and HTTPS upload to Mistral inside `core/` + `platform/`.
* Verify it cleanly via `mesharet-cli` first (press hotkey/Enter $\rightarrow$ record in RAM $\rightarrow$ print transcript to `stdout`), then plug it into Step 2's hotkey/tray loop.
* **Result:** At the end of Step 3, **you already have a usable daily-driver dictation tool on Windows 11!**

#### Step 4: Full Linux Desktop Parity (X11 & Wayland Adapters)
* With `core/` (audio + config + Mistral client) already working cross-platform and your `platform/` interfaces battle-tested on Windows, implement the Linux tray, hotkey, and text-injection adapters on a full graphical Linux setup (testing both X11 and Wayland).

---

**Summary of my counsel:** Validate the **Linux build** briefly next (Step 1) so your cross-platform foundation is proven, then immediately tackle **Hotkey + Text Injection into Excel/Browser** (Step 2) before **Audio + Mistral** (Step 3), because focus-free text injection into complex apps like Google Sheets and Excel is where the trickiest edge cases live.
