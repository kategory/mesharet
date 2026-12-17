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

# Mesharet – Interaction Design & UX Specification (v2)

This document defines the user experience and interaction model for **Mesharet** (desktop application & CLI), independent of its underlying technical implementation.

---

## 1. Core Principles

### 1.1 Behavioral Isomorphism Across Platforms
Mesharet's interaction behavior and muscle memory must be **identical** across **Windows 11**, **Linux (Wayland GUI)**, and the **Linux CLI / Bash Extension**, even though the underlying OS integration mechanisms differ completely (`SendInput`/clipboard vs. `uinput`/Wayland input methods vs. Readline/ZLE).
* `core/` expresses exclusively platform-neutral intents (e.g., *"insert UTF-8 text"*, *"send Enter/Tab/Arrow"*, *"rescue pending text to clipboard"*).
* Neither `core/` nor `platform/` relies on application-specific hacks (such as `if (Google Sheets)`).

### 1.2 The 2-Stage Model
Mesharet intentionally avoids a persistent intermediate state so that regular keyboard shortcuts are never left blocked during everyday work.

* **Stage 0 – Idle State (System Tray):**
  * Mesharet runs unobtrusively in the background (system tray icon visible).
  * Keyboard, mouse, and all applications behave 100% normally (no global keyboard/mouse hooks installed).
  * Clicking the tray icon provides access to settings, mode management, and (optionally) transcript history at any time.
  * Only **a single, freely configurable global hotkey** (default: `Ctrl + Shift + H`, with OS-specific defaults if needed) wakes Mesharet up.
* **Stage 1 – Active Listening Mode (with Mini-HUD):**
  * Pressing the global hotkey jumps **directly** into listening mode—defaulting to the **last used mode** (configurable, alternatively a fixed startup mode).
  * A subtle, non-focus-stealing Mini-HUD appears on screen.
  * Modes can be switched on the fly at any time (even for the sentence currently being spoken before it is committed).

---

## 2. The `hasSpeech` State & Control Keys in Listening Mode (Stage 1)

The goal is an uninterrupted **Power Flow** for prose, bullet points, spreadsheets (Excel, LibreOffice Calc, Google Sheets), chats, and command lines—seamlessly combining speech, free manual typing, and keyboard/mouse navigation.

### 2.1 `hasSpeech` Semantics (Speaking vs. Manual Typing & Navigation)
* **`hasSpeech == true` (uncommitted spoken utterance present):**
  * Pressing any commit/control key triggers its Mesharet action below and immediately resets `hasSpeech` to `false`.
* **`hasSpeech == false` (no uncommitted speech yet, or immediately after a commit):**
  * **All keys**—including `Space`, `Enter`, Numpad `Enter`, `Shift + Enter`, `Tab`, `Backspace`, and Arrow keys (`↑ ↓ ← →`)—pass **1:1 straight through** to the target application.
  * This allows typing multi-word phrases (`A B C`), fixing typos with `Backspace`, and freely navigating cells/lines without leaving Stage 1.
  * Only **`Esc`** (and the global hotkey `Ctrl + Shift + H`) always exits Stage 1 back to Stage 0 regardless of `hasSpeech`.
* **Live audio buffering (automatic VAD + pre-roll):**
  * Entering Stage 1 starts capturing microphone audio in RAM (16 kHz mono PCM) with a ~450 ms pre-roll ring buffer and lightweight RMS Voice Activity Detection.
  * Silence keeps `hasSpeech == false` (all keys pass through 1:1); normal typing while `hasSpeech == false` briefly gates VAD so keyboard clicks do not trigger speech. Sustained speech flips `hasSpeech = true` and lights the HUD indicator pill **Kategory Orange (`#FF7E00`)**.

### 2.2 Control Keys When `hasSpeech == true`

| Key | Power Mode (Default) | Safety Option (Configurable) | Typical Use Case |
| :--- | :--- | :--- | :--- |
| **`Space`** | Insert text + **exactly one trailing space**; stay in field/cell & keep listening | unchanged | Running prose, multi-utterance spreadsheet cells kept open for further speech or manual typing |
| **`Enter`** *(main & Numpad `Enter`)* | Insert text + **pass `Enter` through** & keep listening | **Double-Enter:** 1st `Enter` inserts text only; 2nd `Enter` (with empty speech buffer) passes `Enter` through | Bullet points, Excel/Calc/Google Sheets (commit & jump row down), fast messaging, symmetric left/right-hand mouse+keyboard flow |
| **`Shift + Enter`** | Insert text + **pass `Shift + Enter` through** & keep listening | unchanged | New line in chat apps (WhatsApp, Teams, Slack) without sending the message |
| **`Tab`** | Insert text (**without** trailing space) + **pass `Tab` through** & keep listening | unchanged | Excel/Calc/Google Sheets (commit & jump column right), web forms, terminal autocompletion (`rm -r Hou` + `Tab`) |
| **Arrow keys (`↑ ↓ ← →`)** | Insert text (**without** trailing space) + **pass Arrow key through** & keep listening | unchanged | Fast directional cell-to-cell entry in spreadsheets and table navigation |
| **`Backspace`** | Discard the current uncommitted utterance (`hasSpeech = false`) & immediately start over (stay in listening mode) | unchanged | Instantly recover from slips of the tongue |
| **`Esc`** *(always active in Stage 1)* | Exit listening mode immediately → return to **Stage 0** (default: discard uncommitted utterance) | Optional: still process spoken audio & save safely to clipboard | Clean cancel / end dictation |

**Special Rule for Command-Line Mode:**
In CLI/terminal mode, `Enter` defaults to **inserting text only** without passing `Enter` through, ensuring commands (such as `rm -rf ...`) can be reviewed before execution (overridable per mode configuration).

---

## 3. Deterministic Spacing, Text Injection & Mixing Speaking/Typing

### 3.1 Deterministic Spacing (No Context Reading)
* Mesharet **never** reads characters before or after the cursor (no UIA/AT-SPI inspection, no clipboard probes) and **never** prepends a leading space.
* `Space` as a commit key appends **exactly one trailing space**; `Enter`, `Shift + Enter`, `Tab`, and Arrow keys append **no** trailing space.
* When manually typing (`hasSpeech == false`), the user controls spacing completely. This prevents broken paths/identifiers (`abc.def`) and guarantees identical, predictable behavior on every OS and app.

### 3.2 Spreadsheet Open-Cell Compatibility (Without App Detection)
* Text injection initiates entry like genuine typing (opening spreadsheet cell-edit mode in Excel, LibreOffice Calc, and Google Sheets automatically without `F2` or app-specific checks), followed by atomic insertion of the remaining text and a brief generic settle delay before any follow-up commit key.
* As a result, `Space` keeps spreadsheet cells open for continued speech or manual typing, while `Enter`, `Tab`, and Arrow keys commit cleanly and advance across cells.

### 3.3 Mixing Speaking & Typing (Auto-Passthrough)
* Standard letter, number, and symbol keys are **never** intercepted in listening mode; they pass straight through to the target application.
* Once live audio capture is integrated, typing pauses speech recognition briefly (preventing keyboard clicks from being transcribed) and seamlessly resumes afterward.

---

## 4. Modes & Configurability

* **Lean Out-of-the-Box Set (4 Core Modes):**
  1. **Verbatim (`V`):** Unmodified speech-to-text transcription (`voxtral-mini-transcribe-3-0`, no LLM).
  2. **Copy Edit (`C`, default):** Spelling, capitalization, punctuation (omitting trailing periods on non-sentence fragments/list items), grammar, duplicate-word & obvious hesitation-filler removal while preserving the speaker's natural voice, tone, and level of formality.
  3. **Editorial (`E`):** Deep editorial rewriting, spoken inline meta-instructions (e.g., audience/register framing removed from the output), and fact-checking / knowledge completion.
  4. **Command Line (`T`):** Linux Bash command-line syntax only (`Enter` inserts without executing).
* **Extensible Profile System:**
  * Users can create any number of custom modes (e.g., *PowerShell*, *Bash with personal voice aliases*, *Translation*).
  * Each mode configures: name/shortcut label, system prompt, model choice (fast vs. thorough), `Enter` behavior (pass-through vs. insert-only), and keybinding.
* **Mode Keybindings:**
  * Any key combination is configurable (including built-in presets for desktop/laptop and Windows/Linux).
  * **Default Binding:** `Left Alt + Letter` (`A`–`Z`) or `Left Alt + Digit` (`1`–`0`). Binding strictly to **Left Alt** (without `Ctrl`) prevents collisions with `AltGr` characters (`@`, `{`, `}`, `\`, `€`) on German and international keyboard layouts.
  * **Reserved Keys:** System shortcuts (`Alt + Tab`, `Alt + F4`) as well as hardware/media keys (volume up/down, etc.) are never captured.

---

## 5. Latency, Pipelining, Mouse Navigation & Focus-Change Safety Net

### 5.1 Pipelining (Default) vs. Blocking (Option)
* **Pipelining (Default):** After pressing a commit key (`Enter`/`Space`/`Tab`/Arrow), the user can immediately start speaking the next sentence while the AI is still processing the previous one.
* **Blocking (Option):** The microphone stays paused until the current utterance has been fully processed and inserted.

### 5.2 Mouse Navigation & Focus-Change Safety Net
To support scattered spreadsheet cell navigation while strictly preventing misdirected output:

* **No Mouse-Click Interception:** Left clicks are **never** swallowed, delayed, or hijacked as commit triggers (ensuring clean timing and Wayland compatibility).
* **Scrolling (Mouse Wheel):** Always allowed; never interrupts listening mode.
* **Mouse Click Inside the Same Window** (excluding the Mini-HUD):
  * **`hasSpeech == false` AND pipeline empty:** **Allowed** — listening mode stays active, enabling the power flow: *click cell → speak → `Tab`/`Enter` → scroll → click next cell*.
  * **`hasSpeech == true` OR pipeline active:** **Safety net triggers** — pending injection is cancelled, pending text is safely placed on the **clipboard**, `hasSpeech` resets to `false`, and the Mini-HUD notifies the user (*"Click with pending speech – text copied to clipboard"*). Listening mode remains active in the current window.
* **Real Window Switch (`Alt + Tab` or clicking another window):**
  * Always triggers the safety net: if speech or pipeline output is pending, it is **never** typed blindly into the new target—instead it is copied to the **clipboard** and the Mini-HUD shows a brief alert (*"Focus changed – text copied to clipboard"*).
  * Listening mode **immediately shuts off** (same as `Esc` → return to **Stage 0**).

---

## 6. Mini-HUD (Visual Feedback & Mouse Control)

* **Non-Focus-Stealing & Freely Draggable Window:** The Mini-HUD must never steal input focus from the active target application when appearing, when clicked, or when dragged to another screen position (remembers its dragged position within the session so it never blocks target UI elements).
* **Display Elements:**
  * Clear state indicator distinguishing **Speech Ready**, **Listening (free typing/navigation)**, *Processing/Pipeline*, and temporary **Clipboard Alert** states.
  * Persistent **Speech Buffer Indicator pill** (kept in production): glows **Kategory Orange (`#FF7E00`)** whenever uncommitted speech/audio is buffered (`hasSpeech == true`), and stays **neutral Gray (`#9A9999`)** when empty (`hasSpeech == false`)—so the user immediately sees after a pause whether they are mid-utterance.
  * Compact single-letter mode buttons (`V`, `C`, `E`, `T`) with non-focus-stealing hover tooltips showing each mode's full name and behavior.
  * Brief status alerts (e.g., clipboard fallback notifications).
* **Mouse Interaction:**
  * Clicking any mode button (`V`, `C`, `E`, `T`) switches directly to that mode without stealing focus.
  * Clicking `Esc` exits Stage 1 without stealing focus.
  * A gear icon opens the settings (planned).
* Returning to **Stage 0** hides the Mini-HUD completely (after a brief 2.5 s display if a clipboard-rescue alert was triggered).

---

## 7. Command-Line Variant (`mesharet-cli`)

For pure terminal environments (headless Linux, SSH sessions), scripting, and automation, a separate binary without GUI dependencies is provided:

* **Shell Integration (Bash / Zsh):** A configurable shell keybinding invokes `mesharet-cli` and places the transcribed command directly onto the current command line for review before execution. Native shell `Tab` completion remains completely untouched.
* **Unix Filter / Batch Mode:** Supports standard I/O (pipes, files, exit codes), e.g., for automated transcription and revision of audio files.

---

## 8. Deferred Backlog / Future Power-User Options

* **Pure-Mouse Operation:** Optional commit bindings via extra mouse buttons (`Mouse 4` / `Mouse 5`) or Unix middle-click are intentionally deferred until the core keyboard + hybrid mouse flow is battle-tested across all platforms.
