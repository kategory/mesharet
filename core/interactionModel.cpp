#include "core/interactionModel.hpp"

#include <utility>

namespace mesharet::core {

namespace {

[[nodiscard]] std::string listeningStatusForState(bool hasSpeech) {
    if (hasSpeech) {
        return "Speech ready: Space / Enter / Tab / Arrows / Backspace / Esc";
    }
    return "Free typing & nav (Alt+S, F9, or [+ Speech] to simulate speech)";
}

} // namespace

std::string_view dictationModeLabel(DictationMode mode) noexcept {
    switch (mode) {
        case DictationMode::rawTranscript:
            return "Raw Transcript";
        case DictationMode::lightPolish:
            return "Light Polish";
        case DictationMode::editorial:
            return "Editorial / Fact-Check";
        case DictationMode::commandLine:
            return "Command Line";
    }
    return "Raw Transcript";
}

std::string_view dictationModeShortLabel(DictationMode mode) noexcept {
    switch (mode) {
        case DictationMode::rawTranscript:
            return "R - Raw";
        case DictationMode::lightPolish:
            return "P - Polish";
        case DictationMode::editorial:
            return "E - Editorial";
        case DictationMode::commandLine:
            return "T - Terminal";
    }
    return "R - Raw";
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
    speechPending = interactionConfig.startWithSimulatedSpeech;
    awaitingSecondEnter = false;
    return InteractionAction{
        .consumed = true,
        .nextStage = stage,
        .hasSpeechAfter = speechPending,
        .hudVisible = true,
        .statusMessage = listeningStatusForState(speechPending),
    };
}

InteractionAction InteractionController::exitListening() {
    stage = Stage::idle;
    speechPending = false;
    awaitingSecondEnter = false;
    return InteractionAction{
        .consumed = true,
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

InteractionAction InteractionController::simulateSpeech() {
    return setHasSpeech(true);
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
            return setMode(DictationMode::commandLine);
        case DictationMode::commandLine:
            return setMode(DictationMode::rawTranscript);
        case DictationMode::lightPolish:
            return setMode(DictationMode::editorial);
        case DictationMode::editorial:
            return setMode(DictationMode::commandLine);
    }
    return setMode(DictationMode::rawTranscript);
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
            std::string text = interactionConfig.staticTestText;
            text.push_back(' ');
            return InteractionAction{
                .consumed = true,
                .textToInsert = std::move(text),
                .followUpKey = FollowUpKey::none,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = "Inserted + Space (free typing active)",
            };
        }
        case ControlKey::enter: {
            const bool passEnter = modePassesEnterThroughByDefault(mode);
            if (!passEnter) {
                speechPending = false;
                awaitingSecondEnter = false;
                return InteractionAction{
                    .consumed = true,
                    .textToInsert = interactionConfig.staticTestText,
                    .followUpKey = FollowUpKey::none,
                    .nextStage = Stage::listening,
                    .hasSpeechAfter = false,
                    .hudVisible = true,
                    .statusMessage = "Inserted (Terminal: Enter held)",
                };
            }

            if (interactionConfig.doubleEnterSafety) {
                if (!awaitingSecondEnter) {
                    speechPending = false;
                    awaitingSecondEnter = true;
                    return InteractionAction{
                        .consumed = true,
                        .textToInsert = interactionConfig.staticTestText,
                        .followUpKey = FollowUpKey::none,
                        .nextStage = Stage::listening,
                        .hasSpeechAfter = false,
                        .hudVisible = true,
                        .statusMessage = "Inserted (press Enter again to send)",
                    };
                }
                speechPending = false;
                awaitingSecondEnter = false;
                return InteractionAction{
                    .consumed = true,
                    .textToInsert = {},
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
                .textToInsert = interactionConfig.staticTestText,
                .followUpKey = FollowUpKey::enter,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = "Inserted + Enter (free typing active)",
            };
        }
        case ControlKey::shiftEnter: {
            speechPending = false;
            awaitingSecondEnter = false;
            return InteractionAction{
                .consumed = true,
                .textToInsert = interactionConfig.staticTestText,
                .followUpKey = FollowUpKey::shiftEnter,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = "Inserted + Shift+Enter (free typing active)",
            };
        }
        case ControlKey::tab: {
            speechPending = false;
            awaitingSecondEnter = false;
            return InteractionAction{
                .consumed = true,
                .textToInsert = interactionConfig.staticTestText,
                .followUpKey = FollowUpKey::tab,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = "Inserted + Tab (free typing active)",
            };
        }
        case ControlKey::backspace: {
            speechPending = false;
            awaitingSecondEnter = false;
            return InteractionAction{
                .consumed = true,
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
                .textToInsert = interactionConfig.staticTestText,
                .followUpKey = arrowFollowUp,
                .nextStage = Stage::listening,
                .hasSpeechAfter = false,
                .hudVisible = true,
                .statusMessage = std::string{"Inserted + Arrow "} + std::string{arrowName} +
                                 " (free typing active)",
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

    speechPending = false;
    awaitingSecondEnter = false;
    return InteractionAction{
        .consumed = true,
        .textToCopyToClipboard = interactionConfig.staticTestText,
        .cancelPendingPipeline = pipelineBusy,
        .nextStage = Stage::listening,
        .hasSpeechAfter = false,
        .hudVisible = true,
        .statusMessage = "Click with pending speech - text copied to clipboard",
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

    const bool hasPendingOutput = speechPending || pipelineBusy;
    stage = Stage::idle;
    speechPending = false;
    awaitingSecondEnter = false;

    if (hasPendingOutput) {
        return InteractionAction{
            .consumed = true,
            .textToCopyToClipboard = interactionConfig.staticTestText,
            .cancelPendingPipeline = pipelineBusy,
            .nextStage = Stage::idle,
            .hasSpeechAfter = false,
            .hudVisible = true,
            .hudTemporaryAlert = true,
            .statusMessage = "Focus changed - text copied to clipboard",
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
