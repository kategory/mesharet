// Copyright (C) 2026 Jörg Kunze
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

#pragma once

#include "core/aiConfig.hpp"
#include "core/httpClient.hpp"
#include "core/interactionModel.hpp"
#include "core/mistralClient.hpp"
#include "core/promptAmendment.hpp"
#include "core/uiSpec.hpp"
#include "core/vadAudioBuffer.hpp"
#include "platform/audioCapture.hpp"
#include "platform/desktopApp.hpp"
#include "platform/linux/linuxDbusBridge.hpp"
#include "platform/linux/linuxInputProxy.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace mesharet::platform {

class LinuxDesktopApp final : public IDesktopApp {
public:
    explicit LinuxDesktopApp(core::InteractionConfig config);
    ~LinuxDesktopApp() override;

    LinuxDesktopApp(const LinuxDesktopApp&) = delete;
    LinuxDesktopApp& operator=(const LinuxDesktopApp&) = delete;
    LinuxDesktopApp(LinuxDesktopApp&&) = delete;
    LinuxDesktopApp& operator=(LinuxDesktopApp&&) = delete;

    [[nodiscard]] std::expected<void, std::string> run() override;

private:
    using Clock = std::chrono::steady_clock;

    enum class AppEventType : std::uint8_t {
        toggleHotkey,
        controlKey,
        reservedAltLetter,
        speechDetected,
        mouseButtonPressed,
        pipelineResultReady,
    };

    struct AppEvent {
        AppEventType type{AppEventType::toggleHotkey};
        core::ControlKey controlKey{core::ControlKey::escape};
        char altLetter{'\0'};
    };

    struct PendingInjection {
        std::string textToInsert;
        core::FollowUpKey followUpKey{core::FollowUpKey::none};
        bool useCtrlShiftV{false};
        bool openedCellEditor{false};
    };

    struct PipelineJob {
        bool isPromptAmendment{false};
        std::uint64_t generation{0};
        std::uint32_t targetWindowId{0};
        bool useCtrlShiftV{false};
        core::DictationMode mode{core::DictationMode::copyEdit};
        std::shared_ptr<core::MistralClient> client;
        std::vector<std::byte> wavBytes;
        bool appendTrailingSpace{false};
        core::FollowUpKey followUpKey{core::FollowUpKey::none};
        bool forceClipboardOnly{false};
    };

    struct PipelineCompletedResult {
        bool isPromptAmendment{false};
        std::uint64_t generation{0};
        std::uint32_t targetWindowId{0};
        bool useCtrlShiftV{false};
        bool appendTrailingSpace{false};
        core::FollowUpKey followUpKey{core::FollowUpKey::none};
        bool forceClipboardOnly{false};
        std::expected<core::DictationResult, std::string> result;
        std::expected<std::string, std::string> promptResult;
    };

    struct ClipboardSnapshot {
        bool hadText{false};
        std::string text;
    };

    core::InteractionController controller;
    core::PipelineConfig pipelineConfig;
    core::VadAudioBuffer vadBuffer;
    core::PromptAmendmentController promptAmendment;
    std::unique_ptr<IAudioCapture> audioCapture;
    std::unique_ptr<core::IHttpClient> httpClient;
    std::shared_ptr<core::MistralClient> mistralClient;
    LinuxInputProxy inputProxy;
    LinuxDbusBridge dbusBridge;

    int appWakeupFd{-1};
    int signalFd{-1};
    bool quitRequested{false};
    bool startupPromptChecked{false};

    // Lock-free mirrors queried from LinuxInputProxy's keyboard thread.
    std::atomic<bool> atomicListening{false};
    std::atomic<bool> atomicHasSpeech{false};
    std::atomic<bool> atomicAwaitingSecondEnter{false};

    // Cross-thread event queue drained strictly on the main thread.
    std::mutex eventMutex;
    std::deque<AppEvent> pendingEvents;

    // Focus, HUD, and generation state (main thread only).
    std::uint32_t targetWindowId{0};
    std::uint32_t currentFocusedWindowId{0};
    std::string currentFocusedWmClass;
    bool pointerOverHud{false};
    std::uint64_t activeTargetGeneration{1};
    bool hudVisible{false};
    core::HudVisualState hudVisualState{core::HudVisualState::listeningFree};
    std::string hudStatusText{"Idle"};

    // Non-blocking timer-sequenced text injection state (main thread only).
    std::deque<PendingInjection> injectionQueue;
    bool injectionInFlight{false};
    std::optional<ClipboardSnapshot> savedClipboard;
    std::string lastInjectedClipboardText;

    std::optional<Clock::time_point> pasteShortcutDeadline;
    std::optional<Clock::time_point> followUpKeyDeadline;
    std::optional<Clock::time_point> nextInjectionDeadline;
    std::optional<Clock::time_point> restoreClipboardDeadline;
    std::optional<Clock::time_point> hideAlertHudDeadline;

    // FIFO Mistral AI pipeline worker state.
    std::mutex pipelineMutex;
    std::condition_variable pipelineCv;
    std::deque<PipelineJob> pipelineJobs;
    std::deque<PipelineCompletedResult> completedResults;
    bool pipelineStopping{false};
    std::atomic<std::size_t> inFlightPipelineJobs{0};
    std::thread pipelineThread;

    void cleanup();
    void postEvent(AppEvent event);
    void drainEvents();
    void syncAtomicPredicateState() noexcept;
    [[nodiscard]] bool shouldSwallowFromInputThread(core::ControlKey key) const noexcept;
    [[nodiscard]] std::uint64_t monotonicNowMs() const noexcept;

    [[nodiscard]] bool ensureMistralClientReady(std::string& errorMessage);
    [[nodiscard]] bool startLiveAudioCapture(std::string& errorMessage);
    void stopLiveAudioCapture();
    void startPipelineWorker();
    void stopPipelineWorker();
    void pipelineWorkerLoop();
    void enqueueAudioPipelineJob(bool appendTrailingSpace, core::FollowUpKey followUpKey,
                                 bool forceClipboardOnly);
    void enqueuePromptAmendmentJob(std::vector<std::int16_t> samples);
    void syncPromptAmendmentToClient();
    void handlePipelineResults();

    [[nodiscard]] bool isPipelineBusy() const noexcept;
    [[nodiscard]] core::HudVisualState currentHudVisualState() const noexcept;
    [[nodiscard]] std::string buildUiSnapshotJson() const;
    void publishHudState();
    void handleUiAction(std::string_view actionId, std::string_view payload = {});
    void showUserError(std::string_view title, std::string_view message);

    void handleToggleListeningRequest();
    void handleReservedAltLetter(char lowerLetter);
    void handleFocusChanged(std::uint32_t windowId, std::string_view wmClass);
    void applyAction(const core::InteractionAction& action);

    void enqueueInjection(std::string textToInsert, core::FollowUpKey followUpKey,
                          bool useCtrlShiftV);
    void startNextInjection();
    void handlePasteShortcutTimer();
    void handleFollowUpKeyTimer();
    void handleNextInjectionTimer();
    void handleRestoreClipboardTimer();
    void handleHideAlertHudTimer();
    void rescueQueuedInjectionsToClipboard();
    void cancelPendingInjections();
    [[nodiscard]] std::expected<void, std::string> copyTextPermanently(std::string_view text);

    [[nodiscard]] int computeNextPollTimeoutMs() const;
    void processExpiredTimers();
};

} // namespace mesharet::platform
