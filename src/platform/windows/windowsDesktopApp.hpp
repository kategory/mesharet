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
#include "platform/windows/windowsMiniHud.hpp"
#include "platform/windows/windowsTextInjector.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct HHOOK__;
struct HICON__;
struct HWINEVENTHOOK__;
struct HWND__;

namespace mesharet::platform {

class WindowsDesktopApp final : public IDesktopApp {
public:
    explicit WindowsDesktopApp(core::InteractionConfig config);
    ~WindowsDesktopApp() override;

    WindowsDesktopApp(const WindowsDesktopApp&) = delete;
    WindowsDesktopApp& operator=(const WindowsDesktopApp&) = delete;
    WindowsDesktopApp(WindowsDesktopApp&&) = delete;
    WindowsDesktopApp& operator=(WindowsDesktopApp&&) = delete;

    [[nodiscard]] std::expected<void, std::string> run() override;

private:
    struct PendingInjection {
        std::string fullText;
        std::string remainingText;
        core::FollowUpKey followUpKey{core::FollowUpKey::none};
    };

    struct PipelineJob {
        bool isPromptAmendment{false};
        std::uint64_t generation{0};
        HWND__* targetWindowRoot{nullptr};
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
        HWND__* targetWindowRoot{nullptr};
        bool appendTrailingSpace{false};
        core::FollowUpKey followUpKey{core::FollowUpKey::none};
        bool forceClipboardOnly{false};
        std::expected<core::DictationResult, std::string> result;
        std::expected<std::string, std::string> promptResult;
    };

    core::InteractionController controller;
    core::PipelineConfig pipelineConfig;
    core::VadAudioBuffer vadBuffer;
    core::PromptAmendmentController promptAmendment;
    std::unique_ptr<IAudioCapture> audioCapture;
    std::unique_ptr<core::IHttpClient> httpClient;
    std::shared_ptr<core::MistralClient> mistralClient;
    WindowsTextInjector textInjector;
    WindowsMiniHud miniHud;

    void* singleInstanceMutex{nullptr};
    HWND__* messageWindow{nullptr};
    HWND__* targetWindowRoot{nullptr};
    HICON__* trayIcon{nullptr};
    HHOOK__* keyboardHook{nullptr};
    HHOOK__* mouseHook{nullptr};
    HWINEVENTHOOK__* foregroundEventHook{nullptr};
    unsigned int taskbarCreatedMessage{0};
    bool trayIconAdded{false};
    bool ownsTrayIcon{false};
    bool aboutDialogOpen{false};
    bool configDialogOpen{false};
    bool textEditDialogOpen{false};
    std::uint64_t lastWindowSwitchExitTickMs{0};
    std::uint64_t activeTargetGeneration{1};
    std::array<bool, 256> swallowedVirtualKeys{};
    std::deque<PendingInjection> injectionQueue;
    bool injectionInFlight{false};
    std::deque<std::string> pendingUiActions;
    std::vector<std::string> activeTrayMenuActions;

    std::mutex pipelineMutex;
    std::condition_variable pipelineCv;
    std::deque<PipelineJob> pipelineJobs;
    std::deque<PipelineCompletedResult> completedResults;
    bool pipelineStopping{false};
    std::atomic<std::size_t> inFlightPipelineJobs{0};
    std::thread pipelineThread;

    enum class ConfigPromptMode {
        manual,
        startupPrompt,
        usageAttemptPrompt,
    };

    void cleanup();
    [[nodiscard]] bool addTrayIcon(bool showStartupBalloon);
    void updateTrayTooltip();
    void removeTrayIcon();
    void showTrayContextMenu();
    void handleUiAction(std::string_view actionId, std::string_view payload = {});
    void drainPendingUiActions();
    void updateHud(bool showWindow, core::HudVisualState state, std::string_view statusText);
    void showTextEditDialog(const core::TextEditDialogSpec& spec);
    void syncPromptAmendmentToClient();
    void enqueuePromptAmendmentJob(std::vector<std::int16_t> samples);
    bool showConfigDialog(ConfigPromptMode promptMode = ConfigPromptMode::manual);
    void handleToggleListeningRequest();
    void showAboutDialog();
    void invalidateMistralClient();

    [[nodiscard]] bool ensureMistralClientReady(std::string& errorMessage);
    [[nodiscard]] bool startLiveAudioCapture(std::string& errorMessage);
    void stopLiveAudioCapture();
    void startPipelineWorker();
    void stopPipelineWorker();
    void pipelineWorkerLoop();
    void enqueueAudioPipelineJob(bool appendTrailingSpace, core::FollowUpKey followUpKey,
                                 bool forceClipboardOnly);
    void handlePipelineResults();

    [[nodiscard]] bool installStage1Hooks();
    void uninstallStage1Hooks();
    [[nodiscard]] bool isPipelineBusy() const noexcept;
    [[nodiscard]] core::HudVisualState currentHudVisualState() const noexcept;
    void rescueQueuedInjectionsToClipboard();
    void cancelPendingInjections();
    void applyAction(const core::InteractionAction& action);

    void enqueueInjection(std::string textToInsert, core::FollowUpKey followUpKey);
    void startNextInjection();
    void handlePasteRemainderTimer();
    void handleFollowUpTimer();
    void handleNextInjectionTimer();
    void handleRestoreClipboardTimer();
    void handleHideAlertHudTimer();

    static long long __stdcall windowProc(HWND__* hwnd, unsigned int message,
                                          unsigned long long wParam, long long lParam);
    static long long __stdcall lowLevelKeyboardProc(int code, unsigned long long wParam,
                                                    long long lParam);
    static long long __stdcall lowLevelMouseProc(int code, unsigned long long wParam,
                                                 long long lParam);
    static void __stdcall foregroundWinEventProc(HWINEVENTHOOK__* hook, unsigned long event,
                                                 HWND__* hwnd, long objectId, long childId,
                                                 unsigned long eventThread,
                                                 unsigned long eventTime);

    static WindowsDesktopApp* activeInstance;
};

} // namespace mesharet::platform
