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

# Mesharet User Manual

**Mesharet (משרת)** is a lean, cross-platform voice dictation and text-processing tool written in C++23 for **Windows 11** and **Linux (Wayland / GNOME)**, plus a standalone command-line tool (`mesharet-cli`).

---

## 1. Quick Start & The 2-Stage Model

Mesharet uses a **2-Stage Model** so your keyboard and applications behave 100% normally whenever you are not dictating:

* **Stage 0 — Idle (System Tray / GNOME Top Bar):**
  * Mesharet stays quietly in the Windows System Tray or GNOME top bar.
  * No microphone capture and no keyboard hooks are active.
* **Stage 1 — Active Listening (`Ctrl + Shift + H`):**
  * Press **`Ctrl + Shift + H`** (or left-click the tray icon) to start listening.
  * The non-focus-stealing, freely draggable **Mini-HUD** appears near the bottom of the active monitor.
  * Press **`Esc`** (or **`Ctrl + Shift + H`**, or click **`Esc`** on the Mini-HUD) at any time to stop listening and return to Stage 0.

---

## 2. Everyday Dictation Flow (Power Mode)

While in Stage 1, Mesharet seamlessly combines **speaking**, **manual typing**, and **navigation**:

* **Live Speech Indicator Pill on the Mini-HUD:**
  * **Gray (`Mic`):** No speech buffered (`hasSpeech == false`). **All keys** (`Space`, `Enter`, `Tab`, `Backspace`, Arrows, normal typing) pass **1:1 straight through** to your active application.
  * **Orange (`Speech`):** Spoken audio is buffered in RAM (`hasSpeech == true`). Pressing a commit key below sends the utterance to Mistral and inserts the result.
  * **Blue (`AI...`):** An utterance is currently being transcribed/edited in the background. You can immediately start speaking the next sentence (**pipelining**).

### Commit & Control Keys (When `Speech` Is Buffered)

| Key | Behavior | Typical Use Case |
| :--- | :--- | :--- |
| **`Space`** | Inserts text + **one trailing space**; stays in Stage 1 | Running prose, multi-utterance cells/inputs |
| **`Enter`** *(main & Numpad)* | Inserts text + **passes `Enter` through**; stays in Stage 1 *(held back in Command Line mode)* | Bullet lists, spreadsheets (next row), chat messages (WhatsApp, Antigravity, Teams) |
| **`Shift + Enter`** | Inserts text + **passes `Shift + Enter` through**; stays in Stage 1 | New line in chat apps without sending |
| **`Tab`** | Inserts text *(no trailing space)* + **passes `Tab` through**; stays in Stage 1 | Spreadsheets (next column), web forms |
| **Arrow keys (`↑ ↓ ← →`)** | Inserts text *(no trailing space)* + **passes Arrow key through**; stays in Stage 1 | Fast directional cell navigation |
| **`Backspace`** | Discards the buffered utterance without typing anything; stays in Stage 1 | Instant recovery from a slip of the tongue |
| **`Esc`** *(always active)* | Exits Stage 1 immediately → returns to Stage 0 | Stop dictating |

### Mouse Navigation & Focus-Change Safety Net

* **Scrolling** and **clicking inside the same window** when no speech/AI job is pending are always allowed (ideal for jumping between spreadsheet cells).
* If you **click elsewhere** while speech or an AI job is pending, or **switch to another window** (`Alt + Tab` / clicking another app), Mesharet **never types blindly into the wrong window**: it rescues the result safely to your **clipboard** and shows a brief HUD alert. Switching windows also exits Stage 1 automatically.

---

## 3. Dictation Modes (`V` `C` `E` `T`)

Click **`V`**, **`C`**, **`E`**, or **`T`** directly on the Mini-HUD (hover over any button for its full description), pick a mode from the tray menu, or press **`Left Alt + V / C / E / T`** (Linux Wayland):

| Button | Mode | Pipeline | Intended Use |
| :--- | :--- | :--- | :--- |
| **`V`** | **Verbatim** | Voxtral 3 STT only *(no LLM)* | Fastest raw transcription with zero editorial changes. |
| **`C`** | **Copy Edit** *(default)* | Voxtral 3 STT + Mistral Small 4 | Everyday writing: fixes spelling, capitalization, punctuation (omits trailing `.` on non-sentence fragments/list items), grammar, duplicate words, and obvious hesitation fillers (`uh`, `um`, `äh`, `you know`) while keeping your natural tone and formality. |
| **`E`** | **Editorial** | Voxtral 3 STT + Mistral Large 4 | Deep rewriting, restructuring, **spoken inline meta-instructions**, and **fact-checking / knowledge lookup**. |
| **`T`** | **Command Line** | Voxtral 3 STT *(with Bash `context_bias`)* + Mistral Small 4 | **Linux Bash syntax only** (Linux/Unix terminals & MSYS2/Git Bash). `Enter` inserts the command **without executing it** so you can review before running. |

### Using Spoken Meta-Instructions in Editorial (`E`) Mode

In **Editorial (`E`)** mode, you can speak framing instructions or factual requests directly inside your dictation—Mesharet applies them and removes the meta-instructions from the final output:

* **Audience & register:** *"The following is a short email to a close friend named Max and we use first names / duzen uns. Hey Max, sorry I missed your call yesterday..."*
* **Fact lookup / reference completion:** *"This is regulated in article — I don't know the number, the one describing the right of access in the GDPR."* → *"This is regulated in Article 15 of the GDPR."*

---

## 4. Prompt Amendment (`Ctx` — Voice-Recorded Context Prompt)

The **`Ctx`** pill on the Mini-HUD lets you record a persistent, session-wide **context prompt** (domain terminology, spelling conventions, tone/register, formatting preferences, or command-line constraints) by voice. Mesharet automatically distills your spoken instruction into concise bullet points and embeds it inside a `<user_context>` block appended to the system prompt in **Copy Edit (`C`)**, **Editorial (`E`)**, and **Command Line (`T`)** modes.

* **Ignored in Verbatim (`V`) mode:** Because Verbatim uses STT only with no LLM, any saved Prompt Amendment does not apply there (the active button appears dimmed while **`V`** is selected).

### `Ctx` Button States

| Appearance | Label | Meaning |
| :--- | :--- | :--- |
| **Gray** *(neutral)* | **`Ctx`** | No Prompt Amendment is saved. Click to start recording one. |
| **Red** *(urgent)* | **`Ctx`** | Recording in progress. Speak your instructions, then click **`Ctx`** again to finish (or press **`Esc`** to cancel). |
| **Blue** *(processing)* | **`...`** | Transcribing and distilling your spoken prompt (temporarily non-clickable). |
| **Orange** *(attention)* | **`Ctx`** | A Prompt Amendment is active and applied to modes **`C`**, **`E`**, and **`T`**. Click to view, edit, re-record, or delete it. |
| **Dimmed Amber** | **`Ctx`** | A Prompt Amendment is saved, but currently inactive because **Verbatim (`V`)** mode is selected. |

### How to Use It

1. **Record:** Click the gray **`Ctx`** button while in Stage 1. Speak your context instructions (e.g., *"Use formal German and keep Kubernetes terms in English"*).
2. **Finish & save:** Click the red **`Ctx`** button again. Mesharet transcribes your speech, distills it into concise instructions, saves it to `config.json` (`promptAmendment`), and turns the button **orange**.
3. **Cancel safely:** Press **`Esc`** while recording to abort without changing any saved prompt or exiting Stage 1.
4. **View, edit, re-record, or delete:** Click the active orange (or dimmed amber) **`Ctx`** button. A dialog opens showing the saved text with **Save**, **Re-record**, **Delete**, and **Close** buttons — clicking **`Ctx`** never deletes your prompt immediately.
5. **Hover tooltip:** Hovering over **`Ctx`** shows a short hint when empty or a preview of the currently saved Prompt Amendment when active.

### Active Dictation Buffer Preservation

You can record a Prompt Amendment **in the middle of an active dictation**:

* Any speech already in your dictation buffer is **paused and preserved** while **`Ctx`** is red.
* Audio spoken during prompt recording never enters the dictation buffer and is never typed into your target app.
* Once the Prompt Amendment is saved (or cancelled with **`Esc`**), Mesharet returns seamlessly to Listening mode with your dictation buffer intact.

---

## 5. Command Line (`T`) Spoken Meta-Language

In **Command Line (`T`)** mode, Mesharet strictly outputs only the Linux Bash command, flags, and arguments you dictate—it never invents unspoken flags (like `-r`) and ignores automatic STT sentence periods (`"cd."` → `cd`).

Use the following spoken cues (English or German) whenever you need exact case, punctuation, identifier formatting, or quoting:

| Goal | Spoken Cues (English / German) | Example Dictation → Output |
| :--- | :--- | :--- |
| **Uppercase letter** | `capital <X>`, `uppercase <X>`, `big <X>`, `groß <X>`, `großes <X>` | `rm dash capital r f star` → `rm -Rf *` |
| **All-caps word** | `all caps <word>`, `großgeschrieben <word>` | `echo dollar all caps path` → `echo $PATH` |
| **Single dot `.`** | `dot`, `period`, `Punkt`, `current directory` | `cd dot` → `cd .` *(plain `cd` stays `cd`)* |
| **Parent dir `..`** | `dot dot`, `two dots`, `double dot`, `Punkt Punkt` | `cd dot dot` → `cd ..` |
| **Comma `,` / Semicolon `;`** | `comma` / `Komma`, `semicolon` / `Semikolon` | Only emitted when explicitly spoken |
| **Flags `-` / `--`** | `dash` / `minus`, `dash dash` / `double dash` / `minus minus` | `ls dash l a` → `ls -la`; `grep dash dash version` → `grep --version` |
| **Path separator `/`** | `slash` *(spaces around `/` are automatically removed)* | `cp folder slash file dot cpp target` → `cp folder/file.cpp target` |
| **Env variable `$`** | `dollar <VAR>` *(accidental `%VAR` is mapped to `$VAR`)* | `echo dollar PATH` → `echo $PATH` |
| **`camelCase`** | `camel case <words>` / `CamelCase <words>` | `cp folder/file.cpp camel case target folder` → `cp folder/file.cpp targetFolder` |
| **`snake_case`** | `snake case <words>` | `mkdir snake case new project` → `mkdir new_project` |
| **`kebab-case`** | `kebab case <words>` | `mkdir kebab case new project` → `mkdir new-project` |
| **Double quotes `"..."`** | `quoted <words>`, `in quotes <words>`, `in Anführungszeichen <words>` | `echo quoted hello world` → `echo "hello world"` |
| **Single quotes `'...'`** | `single quoted <words>`, `in single quotes <words>` | `grep single quoted foo bar file.txt` → `grep 'foo bar' file.txt` |

---

## 6. Configuration (`config.json` & Environment Variables)

User configuration is stored outside the repository in the standard OS configuration directory:

* **Windows:** `%APPDATA%\mesharet\config.json`
* **Linux:** `$XDG_CONFIG_HOME/mesharet/config.json` *(fallback: `~/.config/mesharet/config.json`)*

Example `config.json`:

```json
{
    "mistralApiKey": "your-mistral-api-key",
    "transcriptionLanguage": "auto",
    "promptAmendment": "- Write in formal German.\n- Keep Kubernetes terminology in English."
}
```

### Supported Settings

* **`mistralApiKey`:** Your Mistral API key (can also be edited via **Tray Menu → Configuration...**). If the `MISTRAL_API_KEY` environment variable is set, it takes precedence over `config.json`.
* **`transcriptionLanguage`:** Optional ISO 639-1 language hint for Voxtral STT:
  * `"auto"` *(default, or omitted)* — automatic language detection (recommended for bilingual English/German dictation).
  * `"en"`, `"de"`, `"fr"`, etc. — pins Voxtral to a fixed input language (useful if short utterances are misdetected or when dictating in a different language than your OS locale).
* **`promptAmendment`:** Optional persistent context prompt recorded or edited via the Mini-HUD **`Ctx`** button (automatically appended inside `<user_context>` for modes **`C`**, **`E`**, and **`T`**; ignored in **`V`**). Omitted or removed when cleared.

---

## 7. Command-Line Tool (`mesharet-cli`)

`mesharet-cli` shares the same C++23 core and is ideal for headless testing, scripts, and inspecting raw STT vs. LLM output:

```powershell
# Show configured per-mode model pairs
mesharet-cli --models

# Record from microphone in RAM until Enter (prints both Raw STT and Final LLM output + ms)
mesharet-cli --record --mode copyedit
mesharet-cli --record --mode terminal --language en

# Transcribe a WAV file
mesharet-cli --transcribe sample.wav --mode editorial

# Test an LLM mode prompt directly on text
mesharet-cli --test-llm "cp folder / file.cpp camel case target folder." --mode terminal
```
