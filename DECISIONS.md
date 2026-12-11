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
2. Calling Mistral's batch transcription (`voxtral-mini-transcribe-3-0`) and revision LLM (`mistral-small-2603`) over HTTPS without ever blocking Windows' `WH_KEYBOARD_LL` hook thread or losing spoken utterances during focus changes.
3. Keeping external third-party headers out of the Git repository while guaranteeing deterministic, non-drifting builds.

### Alternatives Considered
1. **Vendoring third-party headers in Git vs. CMake `FetchContent` with pinned release URLs:** Committing external libraries bloats the repository; unpinned `FetchContent` (`main`/`latest`) risks surprise breakages. Pinning exact release archives (`nlohmann/json` `v3.12.0`, `miniaudio` `0.11.26`) inside `<KATEGORY_TEMPORARY>/mesharet/build/<preset>/_deps` keeps the repository clean and upgrades strictly intentional.
2. **Pulling `libcurl` + OpenSSL on Windows vs. OS-native `WinHTTP` behind `core::IHttpClient`:** `WinHTTP` ships with Windows (TLS 1.3 + system proxy support, zero extra DLLs/vcpkg setup) while `core::MistralClient` stays 100% platform-independent and unit-testable via a mock `IHttpClient`.
3. **Always running the revision LLM vs. mode-controlled pipeline (`Raw` = STT only, `Proofread` = STT + LLM with `reasoning_effort: "none"`):** Skipping the LLM in `R - Raw` provides a fast baseline and side-by-side latency/quality comparison against `P - Proofread`. Disabling reasoning (`"none"`) prevents reasoning-trace latency spikes in live dictation.

### Decision
1. Centralize model identifiers, API base URL, `reasoning_effort`, and mode prompts in `core/aiConfig.{hpp,cpp}` (future foundation for per-mode overrides in `%APPDATA%\mesharet\config.json` and ad-hoc spoken session prompts).
2. Capture 16 kHz mono 16-bit PCM audio strictly in RAM via `miniaudio` (`platform/miniaudioCapture.*`) feeding `core/vadAudioBuffer.*` (450 ms pre-roll ring buffer, RMS VAD, 300 ms typing-click suppression gate) and encode RIFF/WAVE in RAM via `core/wavEncoder.*`.
3. Execute Mistral HTTPS calls on a dedicated FIFO background worker thread (`platform/windows/windowsDesktopApp.cpp`) using `WinHTTP` (`platform/windows/windowsHttpClient.*`). Completed results check a monotonic target generation counter and current foreground window before injecting—automatically routing stale or interrupted utterances to the clipboard instead of typing into the wrong window.
