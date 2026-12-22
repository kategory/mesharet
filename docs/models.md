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

<!--
    AUTO-GENERATED FILE - DO NOT EDIT MANUALLY.
    Source of truth: src/core/modelCatalog.cpp and src/core/aiConfig.cpp
    Regenerate via: cmake --build --preset <preset> --target updateModelsDoc
-->

# Mesharet Built-In Model Catalog

This reference is generated directly from Mesharet's built-in C++23 Model Catalog (`src/core/modelCatalog.cpp`) and mode registry (`src/core/aiConfig.cpp`). Run `mesharet-cli --models` at any time to inspect the active model assignments from the command line.

## 1. Catalog Entries

| Catalog ID | Role | Provider | Provider Model ID | Default `reasoning_effort` | Requires API Key | Description |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `standardTranscription` | Transcription (STT) | Mistral | `voxtral-mini-transcribe-3-0` | — | Yes | Low-latency multilingual speech-to-text transcription. |
| `standardRevision` | Revision (LLM) | Mistral | `mistral-small-2603` | `none` | Yes | Fast revision LLM with reasoning disabled for everyday copy editing, command-line formatting, and prompt distillation. |
| `editorialRevision` | Revision (LLM) | Mistral | `mistral-large-4-0` | `low` | Yes | High-capability LLM with low reasoning effort for substantive rewriting, spoken meta-instructions, and fact-checking. |

## 2. Built-In Mode Assignments

| Mode | Key | Transcription (`STT`) | Revision (`LLM`) | `reasoning_effort` | `Enter` Behavior |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Verbatim** | `V` | `standardTranscription` (`voxtral-mini-transcribe-3-0`) | *(none — STT only)* | — | Passes `Enter` through |
| **Copy Edit** | `C` | `standardTranscription` (`voxtral-mini-transcribe-3-0`) | `standardRevision` (`mistral-small-2603`) | `none` | Passes `Enter` through |
| **Editorial** | `E` | `standardTranscription` (`voxtral-mini-transcribe-3-0`) | `editorialRevision` (`mistral-large-4-0`) | `low` | Passes `Enter` through |
| **Command Line** | `T` | `standardTranscription` (`voxtral-mini-transcribe-3-0`) | `standardRevision` (`mistral-small-2603`) | `none` | Held back (review before run) |
| **Promptify** | — | `standardTranscription` (`voxtral-mini-transcribe-3-0`) | `standardRevision` (`mistral-small-2603`) | `none` | Internal (`Ctx` prompt distillation) |

---

*Back to the [Mesharet User Manual](manual.md).*
