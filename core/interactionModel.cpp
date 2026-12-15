// SPDX-FileCopyrightText: 2026 Jörg Kunze
// SPDX-License-Identifier: GPL-3.0-or-later
//
// This file is part of Mesharet.
//
// Mesharet is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Mesharet is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Mesharet.  If not, see <https://www.gnu.org/licenses/>.

#include "core/interactionModel.hpp"

#include <utility>

namespace mesharet::core {

namespace {

[[nodiscard]] std::string listeningStatusForState(bool hasSpeech) {
    if (hasSpeech) {
        return "Speech buffered: Space / Enter / Tab / Arrows / Backspace / Esc";
    }
    return "Listening (speak to buffer, or type & navigate freely)";
}

} // namespace

std::string_view dictationModeLabel(DictationMode mode) noexcept {
    switch (mode) {
        case DictationMode::rawTranscript:
            return "Raw Transcript";
        case DictationMode::proofread:
            return "Proofread";
        case DictationMode::copyEdit:
            return "Copy Edit";
        case DictationMode::editorial:
            return "Editorial";
        case DictationMode::commandLine:
            return "Command Line";
    }
    return "Proofread";
}

std::string_view dictationModeShortLabel(DictationMode mode) noexcept {
    switch (mode) {
        case DictationMode::rawTranscript:
            return "R - Raw";
        case DictationMode::proofread:
            return "P - Proofread";
        case DictationMode::copyEdit:
            return "C - Copy Edit";
        case DictationMode::editorial:
            return "E - Editorial";
        case DictationMode::commandLine:
            return "T - Terminal";
    }
    return "P - Proofread";
}

bool modePassesEnterThroughByDefault(DictationMode mode) noexcept {
    return mode != DictationMode::commandLine;
}

InteractionController::InteractionController(InteractionConfig config)
    : interactionConfig(std::move(config)), mode(interactionConfig.initialMode) {}

Stage InteractionController::currentStage() const noexcept {
    return stage;
}

DictationMode InteractionController::currentMode() const noexcept {
    return mode;
}

bool InteractionController::hasSpeech() const noexcept {
    return speechPending;
}

bool InteractionController::doubleEnterSafetyEnabled() const noexcept {
    return interactionConfig.doubleEnterSafety;
}

const InteractionConfig& InteractionController::config() const noexcept {
    return interactionConfig;
}

bool InteractionController::shouldSwallowControlKey(ControlKey key) const noexcept {
    if (stage != Stage::listening) {
        return false;
    }
    if (key == ControlKey::escape) {
        return true;
    }
    if (key == ControlKey::enter && awaitingSecondEnter) {
        return true;
    }
    return speechPending;
}

InteractionAction InteractionController::toggleListening() {
    if (stage == Stage::idle) {
        return enterListening();
    }
    return exitListening();
}

InteractionAction InteractionController::enterListening() {
    stage = Stage::listening;
    speechPending = false;
    awaitingSecondEnter = false;
    return InteractionAction{
        .consumed = true,
        .discardBufferedAudio = true,
        .nextStage = stage,
        .hasSpeechAfter = false,
        .hudVisible = true,
        .statusMessage = listeningStatusForState(false),
    };
}

InteractionAction InteractionController::exitListening() {
    const bool hadSpeech = speechPending;
    stage = Stage::idle;
    speechPending = false;
    awaitingSecondEnter = false;
    return InteractionAction{
        .consumed = true,
        .discardBufferedAudio = hadSpeech,
        .nextStage = stage,
        .hasSpeechAfter = false,
        .hudVisible = false,
        .statusMessage = "Idle",
    };
}

InteractionAction InteractionController::setHasSpeech(bool speechAvailable) {
    if (stage != Stage::listening) {
        speechPending = false;
        return InteractionAction{
            .consumed = false,
            .nextStage = stage,
            .hasSpeechAfter = false,
            .hudVisible = false,
            .statusMessage = "Idle",
        };
    }

    speechPending = speechAvailable;
    if (speechPending) {
        awaitingSecondEnter = false;
    }

    return InteractionAction{
        .consumed = true,
        .nextStage = stage,
        .hasSpeechAfter = speechPending,
        .hudVisible = true,
        .statusMessage = listeningStatusForState(speechPending),
    };
}

InteractionAction InteractionController::setMode(DictationMode nextMode) {
    mode = nextMode;
    awaitingSecondEnter = false;
    return InteractionAction{
        .consumed = true,
        .nextStage = stage,
        .hasSpeechAfter = speechPending,
        .hudVisible = (stage == Stage::listening),
        .statusMessage = std::string{"Mode: "} + std::string{dictationModeLabel(mode)},
    };
}

InteractionAction InteractionController::cycleMode() {
    switch (mode) {
        case DictationMode::rawTranscript:
            return setMode(DictationMode::proofread);
        case DictationMode::proofread:
            return setMode(DictationMode::commandLine);
        case DictationMode::copyEdit:
            return setMode(DictationMode::editorial);
        case DictationMode::editorial:
            return setMode(DictationMode::commandLine);
        case DictationMode::commandLine:
            return setMode(DictationMode::rawTranscript);
    }
    return setMode(DictationMode::proofread);
}

InteractionAction InteractionController::handleControlKey(ControlKey key) {
    if (stage != Stage::listening) {
        return InteractionAction{
            .consumed = false,
            .nextStage = stage,
            .hasSpeechAfter = false,
            .hudVisible = false,
            .statusMessage = "Idle",
        };
    }

    if (key == ControlKey::escape) {
        return exitListening();
    }

    if (!shouldSwallowControlKey(key)) {
        return InteractionAction{
            .consumed = false,
            .nextStage = Stage::listening,
            .hasSpeechAfter = false,
            .hudVisible = true,
            .statusMessage = listeningStatusForState(false),
        };
    }

    switch (key) {
        case ControlKey::space: {
            speechPending = false;
            awaitingSecondEnter = false;
            return InteractionAction{
                .consumed = true,
                .commitBufferedAudio = true,
                .appendTrailingSpace = true,
                .followUpKey = FollowUpKey::none,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = "Processing speech (+ Space)...",
            };
        }
        case ControlKey::enter: {
            const bool passEnter = modePassesEnterThroughByDefault(mode);
            if (!passEnter) {
                speechPending = false;
                awaitingSecondEnter = false;
                return InteractionAction{
                    .consumed = true,
                    .commitBufferedAudio = true,
                    .appendTrailingSpace = false,
                    .followUpKey = FollowUpKey::none,
                    .nextStage = Stage::listening,
                    .hasSpeechAfter = false,
                    .hudVisible = true,
                    .statusMessage = "Processing speech (Terminal: Enter held)...",
                };
            }

            if (interactionConfig.doubleEnterSafety) {
                if (!awaitingSecondEnter) {
                    speechPending = false;
                    awaitingSecondEnter = true;
                    return InteractionAction{
                        .consumed = true,
                        .commitBufferedAudio = true,
                        .appendTrailingSpace = false,
                        .followUpKey = FollowUpKey::none,
                        .nextStage = Stage::listening,
                        .hasSpeechAfter = false,
                        .hudVisible = true,
                        .statusMessage = "Processing speech (press Enter again to send)...",
                    };
                }
                speechPending = false;
                awaitingSecondEnter = false;
                return InteractionAction{
                    .consumed = true,
                    .commitBufferedAudio = false,
                    .sendFollowUpImmediately = true,
                    .followUpKey = FollowUpKey::enter,
                    .nextStage = Stage::listening,
                    .hasSpeechAfter = false,
                    .hudVisible = true,
                    .statusMessage = "Sent Enter",
                };
            }

            speechPending = false;
            awaitingSecondEnter = false;
            return InteractionAction{
                .consumed = true,
                .commitBufferedAudio = true,
                .appendTrailingSpace = false,
                .followUpKey = FollowUpKey::enter,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = "Processing speech (+ Enter)...",
            };
        }
        case ControlKey::shiftEnter: {
            speechPending = false;
            awaitingSecondEnter = false;
            return InteractionAction{
                .consumed = true,
                .commitBufferedAudio = true,
                .appendTrailingSpace = false,
                .followUpKey = FollowUpKey::shiftEnter,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = "Processing speech (+ Shift+Enter)...",
            };
        }
        case ControlKey::tab: {
            speechPending = false;
            awaitingSecondEnter = false;
            return InteractionAction{
                .consumed = true,
                .commitBufferedAudio = true,
                .appendTrailingSpace = false,
                .followUpKey = FollowUpKey::tab,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = "Processing speech (+ Tab)...",
            };
        }
        case ControlKey::backspace: {
            speechPending = false;
            awaitingSecondEnter = false;
            return InteractionAction{
                .consumed = true,
                .discardBufferedAudio = true,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = "Discarded speech (free typing active)",
            };
        }
        case ControlKey::arrowUp:
        case ControlKey::arrowDown:
        case ControlKey::arrowLeft:
        case ControlKey::arrowRight: {
            speechPending = false;
            awaitingSecondEnter = false;
            FollowUpKey arrowFollowUp = FollowUpKey::arrowDown;
            std::string_view arrowName = "Down";
            if (key == ControlKey::arrowUp) {
                arrowFollowUp = FollowUpKey::arrowUp;
                arrowName = "Up";
            } else if (key == ControlKey::arrowLeft) {
                arrowFollowUp = FollowUpKey::arrowLeft;
                arrowName = "Left";
            } else if (key == ControlKey::arrowRight) {
                arrowFollowUp = FollowUpKey::arrowRight;
                arrowName = "Right";
            }
            return InteractionAction{
                .consumed = true,
                .commitBufferedAudio = true,
                .appendTrailingSpace = false,
                .followUpKey = arrowFollowUp,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = std::string{"Processing speech (+ Arrow "} +
                                 std::string{arrowName} + ")...",
            };
        }
        case ControlKey::escape:
            return exitListening();
    }

    return exitListening();
}

InteractionAction InteractionController::handleSameWindowClick(bool pipelineBusy) {
    if (stage != Stage::listening) {
        return InteractionAction{
            .consumed = false,
            .nextStage = stage,
            .hasSpeechAfter = false,
            .hudVisible = false,
            .statusMessage = "Idle",
        };
    }

    if (!speechPending && !pipelineBusy) {
        // Clicking inside the same window with no pending speech or pipeline is explicitly allowed
        // (e.g., jumping between scattered spreadsheet cells).
        return InteractionAction{
            .consumed = false,
            .nextStage = Stage::listening,
            .hasSpeechAfter = false,
            .hudVisible = true,
            .statusMessage = listeningStatusForState(false),
        };
    }

    const bool hadSpeech = speechPending;
    speechPending = false;
    awaitingSecondEnter = false;
    return InteractionAction{
        .consumed = true,
        .commitBufferedAudio = hadSpeech,
        .rescuePendingToClipboard = true,
        .cancelPendingPipeline = pipelineBusy,
        .nextStage = Stage::listening,
        .hasSpeechAfter = false,
        .hudVisible = true,
        .statusMessage = "Click with pending speech - rescuing result to clipboard",
    };
}

InteractionAction InteractionController::handleWindowSwitch(bool pipelineBusy) {
    if (stage != Stage::listening) {
        return InteractionAction{
            .consumed = false,
            .nextStage = stage,
            .hasSpeechAfter = false,
            .hudVisible = false,
            .statusMessage = "Idle",
        };
    }

    const bool hadSpeech = speechPending;
    const bool hasPendingOutput = hadSpeech || pipelineBusy;
    stage = Stage::idle;
    speechPending = false;
    awaitingSecondEnter = false;

    if (hasPendingOutput) {
        return InteractionAction{
            .consumed = true,
            .commitBufferedAudio = hadSpeech,
            .rescuePendingToClipboard = true,
            .cancelPendingPipeline = pipelineBusy,
            .nextStage = Stage::idle,
            .hasSpeechAfter = false,
            .hudVisible = true,
            .hudTemporaryAlert = true,
            .statusMessage = "Focus changed - rescuing result to clipboard",
        };
    }

    return InteractionAction{
        .consumed = true,
        .cancelPendingPipeline = false,
        .nextStage = Stage::idle,
        .hasSpeechAfter = false,
        .hudVisible = false,
        .hudTemporaryAlert = false,
        .statusMessage = "Idle",
    };
}

} // namespace mesharet::core
