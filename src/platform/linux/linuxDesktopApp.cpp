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

#include "platform/linux/linuxDesktopApp.hpp"

#include "core/greeting.hpp"
#include "core/userConfig.hpp"
#include "core/wavEncoder.hpp"
#include "platform/autostart.hpp"
#include "platform/httpClientFactory.hpp"
#include "platform/notifier.hpp"

#include <poll.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <memory>
#include <print>
#include <string>
#include <string_view>
#include <utility>

namespace mesharet::platform {

namespace {

constexpr auto pasteShortcutDelay = std::chrono::milliseconds(20);
constexpr auto cellEditorSettleDelay = std::chrono::milliseconds(40);
constexpr auto followUpKeyDelay = std::chrono::milliseconds(90);
constexpr auto nextInjectionDelay = std::chrono::milliseconds(25);
constexpr auto restoreClipboardDelay = std::chrono::milliseconds(350);
constexpr auto hideAlertHudDelay = std::chrono::milliseconds(2500);

[[nodiscard]] bool hasGraphicalSession() {
    const char* wayland = std::getenv("WAYLAND_DISPLAY");
    const char* display = std::getenv("DISPLAY");
    return (wayland != nullptr && wayland[0] != '\0') || (display != nullptr && display[0] != '\0');
}

[[nodiscard]] std::string toLowerAscii(std::string_view input) {
    std::string lowered;
    lowered.reserve(input.size());
    for (const char ch : input) {
        lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return lowered;
}

[[nodiscard]] bool isTerminalWmClass(std::string_view wmClass) {
    if (wmClass.empty()) {
        return false;
    }
    const std::string lower = toLowerAscii(wmClass);
    constexpr std::array<std::string_view, 21> terminalMarkers{
        "org.gnome.terminal",
        "gnome-terminal",
        "org.gnome.console",
        "kgx",
        "ptyxis",
        "kitty",
        "alacritty",
        "konsole",
        "wezterm",
        "foot",
        "tilix",
        "ghostty",
        "terminator",
        "xfce4-terminal",
        "mate-terminal",
        "lxterminal",
        "qterminal",
        "urxvt",
        "xterm",
        "st-256color",
        "sakura",
    };
    for (const std::string_view marker : terminalMarkers) {
        if (lower.find(marker) != std::string::npos) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::string formatTimingSummary(const core::DictationResult& result) {
    if (result.usedRevisionLlm) {
        return "Inserted (STT " + std::to_string(result.transcriptionMs) + " ms, LLM " +
               std::to_string(result.revisionMs) + " ms)";
    }
    return "Inserted (STT " + std::to_string(result.transcriptionMs) + " ms)";
}

} // namespace

LinuxDesktopApp::LinuxDesktopApp(core::InteractionConfig config)
    : controller(config),
      audioCapture(createAudioCapture(core::defaultAudioSampleRateHz, core::defaultAudioChannels)),
      httpClient(createHttpClient()) {}

LinuxDesktopApp::~LinuxDesktopApp() {
    cleanup();
}

std::expected<void, std::string> LinuxDesktopApp::run() {
    if (!hasGraphicalSession()) {
        const auto greeting = core::getGreeting();
        if (!greeting) {
            return std::unexpected(greeting.error());
        }
        const auto notifier = createGuiNotifier();
        return notifier->notify("mesharet", *greeting);
    }

    appWakeupFd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (appWakeupFd < 0) {
        cleanup();
        return std::unexpected(std::string{"Failed to create Linux application eventfd."});
    }

    sigset_t sigMask;
    sigemptyset(&sigMask);
    sigaddset(&sigMask, SIGINT);
    sigaddset(&sigMask, SIGTERM);
    if (sigprocmask(SIG_BLOCK, &sigMask, nullptr) == 0) {
        signalFd = signalfd(-1, &sigMask, SFD_NONBLOCK | SFD_CLOEXEC);
    }

    if (const auto loadedCfg = core::loadUserConfig(); loadedCfg) {
        promptAmendment.loadSavedAmendment(loadedCfg->promptAmendment);
        pipelineConfig.adHocContextPrompt = promptAmendment.currentAmendment();
    }

    LinuxDbusCallbacks dbusCallbacks{
        .onToggleListening = [this]() { handleToggleListeningRequest(); },
        .onInvokeAction = [this](std::string_view actionId) { handleUiAction(actionId); },
        .onInvokeActionWithPayload =
            [this](std::string_view actionId, std::string_view payload) {
                handleUiAction(actionId, payload);
            },
        .onGetUiSnapshotJson = [this]() { return buildUiSnapshotJson(); },
        .onGetAboutInfoJson =
            []() { return core::serializeAboutInfoJson(core::buildAboutInfoSpec()); },
        .onGetConfig =
            []() {
                LinuxConfigSnapshot snapshot;
                if (const auto configPath = core::defaultConfigFilePath(); configPath) {
                    snapshot.configPath = configPath->string();
                }
                if (const auto loaded = core::loadUserConfig(); loaded) {
                    snapshot.mistralApiKey = loaded->mistralApiKey;
                }
                snapshot.envOverrideActive = core::readEnvMistralApiKey().has_value();
                return snapshot;
            },
        .onSetMistralApiKey =
            [this](std::string_view apiKey) -> std::expected<void, std::string> {
                const auto saveResult =
                    core::saveUserConfig(core::UserConfig{.mistralApiKey = std::string{apiKey}});
                if (!saveResult) {
                    return saveResult;
                }
                mistralClient.reset();
                return {};
            },
        .onDeferApiKeyPrompt = []() { return core::saveApiKeyPromptDeferred(true); },
        .onShellBridgeAvailabilityChanged =
            [this](bool available) {
                // When the GNOME Shell extension is connected, Mutter owns Ctrl+Shift+H cleanly
                // in Stage 0 (swallowing it from apps). Otherwise fall back to passive evdev.
                inputProxy.setPassiveHotkeyEnabled(!available);
                if (available) {
                    publishHudState();
                    if (!startupPromptChecked) {
                        startupPromptChecked = true;
                        if (core::shouldPromptForConfiguration(core::ConfigPromptTrigger::startup,
                                                               pipelineConfig)) {
                            dbusBridge.emitConfigPromptRequested("startup");
                        }
                    }
                }
            },
        .onFocusChanged =
            [this](std::uint32_t windowId, std::string_view wmClass) {
                handleFocusChanged(windowId, wmClass);
            },
        .onHudPointerStateChanged = [this](bool overHud) { pointerOverHud = overHud; },
    };

    const auto dbusInit = dbusBridge.initialize(std::move(dbusCallbacks));
    if (!dbusInit) {
        cleanup();
        return std::unexpected(dbusInit.error());
    }
    if (*dbusInit) {
        const auto notifier = createGuiNotifier();
        if (const auto notifyRes = notifier->notify(
                "mesharet",
                "mesharet is already running in the top bar.\n\nPress Ctrl+Shift+H to toggle "
                "listening mode.");
            !notifyRes) {
            std::println(stderr, "Notification warning: {}", notifyRes.error());
        }
        cleanup();
        return {};
    }

    LinuxInputCallbacks inputCallbacks{
        .shouldSwallowControlKey =
            [this](core::ControlKey key) { return shouldSwallowFromInputThread(key); },
        .onControlKey =
            [this](core::ControlKey key) {
                postEvent(AppEvent{.type = AppEventType::controlKey, .controlKey = key});
            },
        .onToggleHotkey = [this]() { postEvent(AppEvent{.type = AppEventType::toggleHotkey}); },
        .onReservedAltLetter =
            [this](char letter) {
                postEvent(AppEvent{.type = AppEventType::reservedAltLetter, .altLetter = letter});
            },
        .onTypingActivity =
            [this]() {
                if (!atomicHasSpeech.load(std::memory_order_acquire)) {
                    vadBuffer.notifyTypingActivity(monotonicNowMs());
                }
            },
        .onMouseButtonPressed =
            [this]() { postEvent(AppEvent{.type = AppEventType::mouseButtonPressed}); },
    };

    const auto inputInit = inputProxy.initialize(std::move(inputCallbacks));
    if (!inputInit) {
        cleanup();
        return std::unexpected(inputInit.error());
    }

    // Enable passive Ctrl+Shift+H until the GNOME Shell bridge registers itself.
    inputProxy.setPassiveHotkeyEnabled(!dbusBridge.hasShellBridge());

    startPipelineWorker();
    syncAtomicPredicateState();
    publishHudState();

    std::println("mesharet Linux daemon running on Session D-Bus (de.kategory.Mesharet).");
    std::println("Press Ctrl+Shift+H to toggle listening mode (Ctrl+C or tray Exit to quit).");

    dbusBridge.emitNotification(
        "mesharet ready",
        "Press Ctrl+Shift+H to start listening. Speak, then press Space, Enter, Tab, or Arrows.",
        false);

    while (!quitRequested) {
        dbusBridge.processPending();
        drainEvents();
        processExpiredTimers();
        if (quitRequested) {
            break;
        }

        std::array<pollfd, 3> pollFds{};
        nfds_t count = 0;

        pollFds[count++] = pollfd{.fd = appWakeupFd, .events = POLLIN, .revents = 0};
        const int busFd = dbusBridge.busFd();
        if (busFd >= 0) {
            pollFds[count++] = pollfd{
                .fd = busFd,
                .events = static_cast<short>(dbusBridge.busEvents() | POLLIN),
                .revents = 0,
            };
        }
        if (signalFd >= 0) {
            pollFds[count++] = pollfd{.fd = signalFd, .events = POLLIN, .revents = 0};
        }

        const int timeoutMs = computeNextPollTimeoutMs();
        const int ready = poll(pollFds.data(), count, timeoutMs);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        if ((pollFds[0].revents & POLLIN) != 0) {
            std::uint64_t val = 0;
            while (read(appWakeupFd, &val, sizeof(val)) > 0) {
            }
        }

        if (signalFd >= 0 && count > 1 && pollFds[count - 1].fd == signalFd &&
            (pollFds[count - 1].revents & POLLIN) != 0) {
            signalfd_siginfo sigInfo{};
            while (read(signalFd, &sigInfo, sizeof(sigInfo)) ==
                   static_cast<ssize_t>(sizeof(sigInfo))) {
            }
            quitRequested = true;
        }
    }

    cleanup();
    return {};
}

void LinuxDesktopApp::cleanup() {
    inputProxy.shutdown();
    stopLiveAudioCapture();
    stopPipelineWorker();
    cancelPendingInjections();

    if (savedClipboard.has_value()) {
        handleRestoreClipboardTimer();
    }

    dbusBridge.shutdown();

    if (appWakeupFd >= 0) {
        close(appWakeupFd);
        appWakeupFd = -1;
    }
    if (signalFd >= 0) {
        close(signalFd);
        signalFd = -1;
    }
}

void LinuxDesktopApp::postEvent(AppEvent event) {
    {
        std::scoped_lock lock(eventMutex);
        pendingEvents.push_back(event);
    }
    if (appWakeupFd >= 0) {
        const std::uint64_t one = 1;
        (void)write(appWakeupFd, &one, sizeof(one));
    }
}

void LinuxDesktopApp::drainEvents() {
    std::deque<AppEvent> ready;
    {
        std::scoped_lock lock(eventMutex);
        ready.swap(pendingEvents);
    }

    for (const auto& event : ready) {
        switch (event.type) {
            case AppEventType::toggleHotkey:
                handleToggleListeningRequest();
                break;
            case AppEventType::controlKey:
                if (event.controlKey == core::ControlKey::escape && promptAmendment.isRecording()) {
                    handleUiAction(core::uiActionId::promptAbort);
                    break;
                }
                // Ensure VAD rising edge is synced even if the user pressed the commit key
                // within microseconds of speaking before the speechDetected event was drained.
                if (controller.currentStage() == core::Stage::listening &&
                    !controller.hasSpeech() && vadBuffer.hasSpeech()) {
                    applyAction(controller.setHasSpeech(true));
                }
                applyAction(controller.handleControlKey(event.controlKey));
                break;
            case AppEventType::reservedAltLetter:
                handleReservedAltLetter(event.altLetter);
                break;
            case AppEventType::speechDetected:
                if (controller.currentStage() == core::Stage::listening && vadBuffer.hasSpeech() &&
                    !controller.hasSpeech()) {
                    applyAction(controller.setHasSpeech(true));
                }
                break;
            case AppEventType::mouseButtonPressed:
                if (controller.currentStage() == core::Stage::listening && !pointerOverHud) {
                    const auto action = controller.handleSameWindowClick(isPipelineBusy());
                    if (action.consumed) {
                        applyAction(action);
                    }
                }
                break;
            case AppEventType::pipelineResultReady:
                handlePipelineResults();
                break;
        }
    }
}

void LinuxDesktopApp::syncAtomicPredicateState() noexcept {
    atomicListening.store(controller.currentStage() == core::Stage::listening,
                          std::memory_order_release);
    atomicHasSpeech.store(controller.hasSpeech(), std::memory_order_release);
    atomicAwaitingSecondEnter.store(controller.shouldSwallowControlKey(core::ControlKey::enter) &&
                                        !controller.hasSpeech(),
                                    std::memory_order_release);
}

bool LinuxDesktopApp::shouldSwallowFromInputThread(core::ControlKey key) const noexcept {
    if (!atomicListening.load(std::memory_order_acquire)) {
        return false;
    }
    if (key == core::ControlKey::escape) {
        return true;
    }
    if (key == core::ControlKey::enter &&
        atomicAwaitingSecondEnter.load(std::memory_order_acquire)) {
        return true;
    }
    return atomicHasSpeech.load(std::memory_order_acquire) || vadBuffer.hasSpeech();
}

std::uint64_t LinuxDesktopApp::monotonicNowMs() const noexcept {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch())
            .count());
}

bool LinuxDesktopApp::ensureMistralClientReady(std::string& errorMessage) {
    if (mistralClient != nullptr) {
        return true;
    }

    const auto apiKey = core::resolveMistralApiKey();
    if (!apiKey) {
        errorMessage = apiKey.error();
        return false;
    }

    core::PipelineConfig effectiveConfig = pipelineConfig;
    effectiveConfig.adHocContextPrompt = promptAmendment.currentAmendment();
    if (const auto userCfg = core::loadUserConfig();
        userCfg && !userCfg->transcriptionLanguage.empty()) {
        effectiveConfig.transcriptionLanguage = userCfg->transcriptionLanguage;
    }

    mistralClient =
        std::make_shared<core::MistralClient>(*httpClient, *apiKey, std::move(effectiveConfig));
    return true;
}

bool LinuxDesktopApp::startLiveAudioCapture(std::string& errorMessage) {
    if (audioCapture == nullptr) {
        errorMessage = "Audio capture backend is unavailable.";
        return false;
    }
    if (audioCapture->isCapturing()) {
        return true;
    }

    vadBuffer.reset();
    const auto startResult = audioCapture->start([this](std::span<const std::int16_t> samples) {
        if (promptAmendment.isRecording()) {
            promptAmendment.pushAudioSamples(samples);
            return;
        }
        const bool becameActive = vadBuffer.pushSamples(samples, monotonicNowMs());
        if (becameActive) {
            postEvent(AppEvent{.type = AppEventType::speechDetected});
        }
    });
    if (!startResult) {
        errorMessage = startResult.error();
        return false;
    }
    return true;
}

void LinuxDesktopApp::stopLiveAudioCapture() {
    if (audioCapture != nullptr && audioCapture->isCapturing()) {
        audioCapture->stop();
    }
    vadBuffer.reset();
}

void LinuxDesktopApp::startPipelineWorker() {
    {
        std::scoped_lock lock(pipelineMutex);
        pipelineStopping = false;
    }
    pipelineThread = std::thread(&LinuxDesktopApp::pipelineWorkerLoop, this);
}

void LinuxDesktopApp::stopPipelineWorker() {
    {
        std::scoped_lock lock(pipelineMutex);
        pipelineStopping = true;
        pipelineJobs.clear();
    }
    pipelineCv.notify_all();
    if (pipelineThread.joinable()) {
        pipelineThread.join();
    }
    inFlightPipelineJobs.store(0, std::memory_order_release);
}

void LinuxDesktopApp::pipelineWorkerLoop() {
    for (;;) {
        PipelineJob job;
        {
            std::unique_lock lock(pipelineMutex);
            pipelineCv.wait(lock, [this]() { return pipelineStopping || !pipelineJobs.empty(); });
            if (pipelineStopping && pipelineJobs.empty()) {
                return;
            }
            job = std::move(pipelineJobs.front());
            pipelineJobs.pop_front();
        }

        if (job.isPromptAmendment) {
            std::expected<std::string, std::string> promptRes;
            if (job.client == nullptr) {
                promptRes = std::unexpected(std::string{"Mistral API client is not initialized."});
            } else {
                promptRes = job.client->processPromptAmendment(job.wavBytes);
            }
            {
                std::scoped_lock lock(pipelineMutex);
                if (!pipelineStopping) {
                    completedResults.push_back(PipelineCompletedResult{
                        .isPromptAmendment = true,
                        .promptResult = std::move(promptRes),
                    });
                }
            }
        } else {
            std::expected<core::DictationResult, std::string> processingResult;
            if (job.client == nullptr) {
                processingResult =
                    std::unexpected(std::string{"Mistral API client is not initialized."});
            } else {
                processingResult = job.client->processUtterance(job.wavBytes, job.mode);
            }

            {
                std::scoped_lock lock(pipelineMutex);
                if (!pipelineStopping) {
                    completedResults.push_back(PipelineCompletedResult{
                        .isPromptAmendment = false,
                        .generation = job.generation,
                        .targetWindowId = job.targetWindowId,
                        .useCtrlShiftV = job.useCtrlShiftV,
                        .appendTrailingSpace = job.appendTrailingSpace,
                        .followUpKey = job.followUpKey,
                        .forceClipboardOnly = job.forceClipboardOnly,
                        .result = std::move(processingResult),
                    });
                }
            }
        }

        postEvent(AppEvent{.type = AppEventType::pipelineResultReady});
    }
}

void LinuxDesktopApp::enqueueAudioPipelineJob(bool appendTrailingSpace,
                                              core::FollowUpKey followUpKey,
                                              bool forceClipboardOnly) {
    const std::vector<std::int16_t> samples = vadBuffer.takeUtterance();
    if (samples.empty()) {
        return;
    }

    std::string clientError;
    if (!ensureMistralClientReady(clientError)) {
        hudStatusText = clientError;
        publishHudState();
        return;
    }

    std::vector<std::byte> wavBytes =
        core::encodePcm16ToWav(samples, core::defaultAudioSampleRateHz, core::defaultAudioChannels);
    const bool useTerminalPaste = (controller.currentMode() == core::DictationMode::commandLine) ||
                                  isTerminalWmClass(currentFocusedWmClass);

    PipelineJob job{
        .generation = activeTargetGeneration,
        .targetWindowId = targetWindowId,
        .useCtrlShiftV = useTerminalPaste,
        .mode = controller.currentMode(),
        .client = mistralClient,
        .wavBytes = std::move(wavBytes),
        .appendTrailingSpace = appendTrailingSpace,
        .followUpKey = followUpKey,
        .forceClipboardOnly = forceClipboardOnly,
    };

    {
        std::scoped_lock lock(pipelineMutex);
        pipelineJobs.push_back(std::move(job));
    }
    inFlightPipelineJobs.fetch_add(1, std::memory_order_acq_rel);
    pipelineCv.notify_one();
}

void LinuxDesktopApp::enqueuePromptAmendmentJob(std::vector<std::int16_t> samples) {
    if (samples.empty()) {
        promptAmendment.failProcessing();
        publishHudState();
        return;
    }

    std::string clientError;
    if (!ensureMistralClientReady(clientError)) {
        promptAmendment.failProcessing();
        hudStatusText = clientError;
        publishHudState();
        showUserError("mesharet", clientError);
        return;
    }

    std::vector<std::byte> wavBytes =
        core::encodePcm16ToWav(samples, core::defaultAudioSampleRateHz, core::defaultAudioChannels);
    PipelineJob job{
        .isPromptAmendment = true,
        .client = mistralClient,
        .wavBytes = std::move(wavBytes),
    };
    {
        std::scoped_lock lock(pipelineMutex);
        pipelineJobs.push_back(std::move(job));
    }
    pipelineCv.notify_one();
}

void LinuxDesktopApp::syncPromptAmendmentToClient() {
    pipelineConfig.adHocContextPrompt = promptAmendment.currentAmendment();
    if (mistralClient != nullptr) {
        mistralClient->setAdHocContextPrompt(pipelineConfig.adHocContextPrompt);
    }
}

void LinuxDesktopApp::handlePipelineResults() {
    std::deque<PipelineCompletedResult> ready;
    {
        std::scoped_lock lock(pipelineMutex);
        ready.swap(completedResults);
    }

    for (auto& item : ready) {
        if (item.isPromptAmendment) {
            if (!item.promptResult) {
                promptAmendment.failProcessing();
                const std::string errText = "Prompt amendment error: " + item.promptResult.error();
                hudStatusText = errText;
                publishHudState();
                showUserError("mesharet", errText);
                continue;
            }
            promptAmendment.completeProcessing(*item.promptResult);
            const std::string saved = promptAmendment.currentAmendment();
            if (const auto saveRes = core::savePromptAmendment(saved); !saveRes) {
                showUserError("mesharet", saveRes.error());
            }
            syncPromptAmendmentToClient();
            hudStatusText = "Context prompt saved";
            publishHudState();
            continue;
        }

        const std::size_t previousCount =
            inFlightPipelineJobs.fetch_sub(1, std::memory_order_acq_rel);
        if (previousCount == 0) {
            inFlightPipelineJobs.store(0, std::memory_order_release);
        }

        if (!item.result) {
            hudStatusText = "AI error: " + item.result.error();
            if (controller.currentStage() == core::Stage::listening) {
                hudVisualState = currentHudVisualState();
                hudVisible = true;
            } else {
                hudVisualState = core::HudVisualState::clipboardAlert;
                hudVisible = true;
                hideAlertHudDeadline = Clock::now() + hideAlertHudDelay;
            }
            publishHudState();
            continue;
        }

        std::string finalText = item.result->finalText;
        if (finalText.empty()) {
            if (controller.currentStage() == core::Stage::listening) {
                hudVisualState = currentHudVisualState();
                hudStatusText = "No speech recognized (listening)";
                hudVisible = true;
            }
            publishHudState();
            continue;
        }

        const bool windowMismatch = (item.targetWindowId != 0 && currentFocusedWindowId != 0 &&
                                     currentFocusedWindowId != item.targetWindowId);
        const bool routeToClipboard =
            item.forceClipboardOnly || (item.generation < activeTargetGeneration) ||
            (controller.currentStage() != core::Stage::listening) || windowMismatch;

        if (routeToClipboard) {
            const auto copyResult = copyTextPermanently(finalText);
            hudStatusText = copyResult ? ("Copied to clipboard (STT " +
                                          std::to_string(item.result->transcriptionMs) + " ms)")
                                       : copyResult.error();
            if (controller.currentStage() == core::Stage::listening) {
                hudVisualState = currentHudVisualState();
                hudVisible = true;
            } else {
                hudVisualState = core::HudVisualState::clipboardAlert;
                hudVisible = true;
                hideAlertHudDeadline = Clock::now() + hideAlertHudDelay;
            }
            publishHudState();
            continue;
        }

        if (item.appendTrailingSpace) {
            finalText.push_back(' ');
        }
        enqueueInjection(std::move(finalText), item.followUpKey, item.useCtrlShiftV);
        hudVisualState = currentHudVisualState();
        hudStatusText = formatTimingSummary(*item.result);
        hudVisible = true;
        publishHudState();
    }
}

bool LinuxDesktopApp::isPipelineBusy() const noexcept {
    return injectionInFlight || !injectionQueue.empty() ||
           inFlightPipelineJobs.load(std::memory_order_acquire) > 0;
}

core::HudVisualState LinuxDesktopApp::currentHudVisualState() const noexcept {
    if (controller.hasSpeech()) {
        return core::HudVisualState::speechReady;
    }
    if (inFlightPipelineJobs.load(std::memory_order_acquire) > 0) {
        return core::HudVisualState::processing;
    }
    return core::HudVisualState::listeningFree;
}

std::string LinuxDesktopApp::buildUiSnapshotJson() const {
    const core::DesktopUiSnapshot snapshot = core::buildDesktopUiSnapshot(
        controller.currentStage(), hudVisualState, controller.currentMode(), hudStatusText,
        controller.hasSpeech(), inFlightPipelineJobs.load(std::memory_order_acquire) > 0,
        hudVisible, isAutostartEnabled(), promptAmendment.state(),
        promptAmendment.currentAmendment());
    return core::serializeDesktopUiSnapshotJson(snapshot);
}

void LinuxDesktopApp::publishHudState() {
    dbusBridge.emitUiSnapshotChanged(buildUiSnapshotJson());
}

void LinuxDesktopApp::handleUiAction(std::string_view actionId, std::string_view payload) {
    const auto parsed = core::parseUiAction(actionId);
    if (!parsed) {
        return;
    }

    switch (parsed->kind) {
        case core::UiActionKind::toggleListening:
            handleToggleListeningRequest();
            return;
        case core::UiActionKind::stopListening:
            (void)promptAmendment.abortRecording();
            applyAction(controller.exitListening());
            return;
        case core::UiActionKind::cycleMode:
            applyAction(controller.cycleMode());
            return;
        case core::UiActionKind::selectMode:
            if (parsed->mode.has_value()) {
                applyAction(controller.setMode(*parsed->mode));
            }
            return;
        case core::UiActionKind::toggleAutostart: {
            const bool targetState = !isAutostartEnabled();
            if (const auto result = setAutostartEnabled(targetState); !result) {
                showUserError("mesharet", result.error());
            }
            publishHudState();
            return;
        }
        case core::UiActionKind::openConfig:
            dbusBridge.emitConfigPromptRequested("manual");
            return;
        case core::UiActionKind::showAbout:
            dbusBridge.emitAboutRequested();
            return;
        case core::UiActionKind::quit:
            quitRequested = true;
            return;
        case core::UiActionKind::promptClick: {
            const auto promptState = promptAmendment.state();
            if (promptState == core::PromptAmendmentState::empty) {
                if (promptAmendment.beginRecording()) {
                    hudStatusText =
                        "Recording context prompt (click Ctx to finish, Esc to cancel)";
                    publishHudState();
                }
            } else if (promptState == core::PromptAmendmentState::recording) {
                auto samples = promptAmendment.finishRecordingForProcessing();
                if (!samples) {
                    hudStatusText = samples.error();
                    publishHudState();
                    showUserError("mesharet", samples.error());
                } else {
                    hudStatusText = "Processing context prompt...";
                    publishHudState();
                    enqueuePromptAmendmentJob(std::move(*samples));
                }
            } else if (promptState == core::PromptAmendmentState::active) {
                const auto dialogSpec =
                    core::buildPromptAmendmentDialogSpec(promptAmendment.currentAmendment());
                dbusBridge.emitTextDialogRequested(core::serializeTextEditDialogJson(dialogSpec));
            }
            return;
        }
        case core::UiActionKind::promptAbort:
            if (promptAmendment.abortRecording()) {
                hudStatusText = "Context prompt recording cancelled";
                publishHudState();
            }
            return;
        case core::UiActionKind::promptSave: {
            promptAmendment.setAmendment(payload);
            const std::string saved = promptAmendment.currentAmendment();
            if (const auto res = core::savePromptAmendment(saved); !res) {
                showUserError("mesharet", res.error());
            }
            syncPromptAmendmentToClient();
            hudStatusText = saved.empty() ? "Context prompt cleared" : "Context prompt updated";
            publishHudState();
            return;
        }
        case core::UiActionKind::promptRerecord:
            if (promptAmendment.beginRecording()) {
                hudStatusText = "Recording context prompt (click Ctx to finish, Esc to cancel)";
                publishHudState();
            }
            return;
        case core::UiActionKind::promptClear:
            promptAmendment.clearAmendment();
            if (const auto res = core::savePromptAmendment({}); !res) {
                showUserError("mesharet", res.error());
            }
            syncPromptAmendmentToClient();
            hudStatusText = "Context prompt deleted";
            publishHudState();
            return;
    }
}

void LinuxDesktopApp::showUserError(std::string_view title, std::string_view message) {
    std::println(stderr, "{}: {}", title, message);
    if (dbusBridge.hasShellBridge()) {
        dbusBridge.emitNotification(title, message, true);
    } else {
        const auto notifier = createGuiNotifier();
        if (const auto notifyRes = notifier->notify(title, message); !notifyRes) {
            std::println(stderr, "Notification warning: {}", notifyRes.error());
        }
    }
}

void LinuxDesktopApp::handleToggleListeningRequest() {
    if (controller.currentStage() == core::Stage::idle &&
        core::shouldPromptForConfiguration(core::ConfigPromptTrigger::usageAttempt,
                                           pipelineConfig)) {
        if (dbusBridge.hasShellBridge()) {
            dbusBridge.emitConfigPromptRequested("usageAttempt");
        } else {
            showUserError("mesharet",
                          "A Mistral API key is required before starting dictation. Configure it "
                          "in ~/.config/mesharet/config.json or set MISTRAL_API_KEY.");
        }
        return;
    }
    applyAction(controller.toggleListening());
}

void LinuxDesktopApp::handleReservedAltLetter(char lowerLetter) {
    if (controller.currentStage() != core::Stage::listening) {
        return;
    }

    switch (lowerLetter) {
        case 'v':
            applyAction(controller.setMode(core::DictationMode::verbatim));
            break;
        case 'c':
            applyAction(controller.setMode(core::DictationMode::copyEdit));
            break;
        case 'e':
            applyAction(controller.setMode(core::DictationMode::editorial));
            break;
        case 't':
            applyAction(controller.setMode(core::DictationMode::commandLine));
            break;
        default:
            // Reserved Left Alt + A..Z combination (swallowed cleanly without leaking).
            break;
    }
}

void LinuxDesktopApp::handleFocusChanged(std::uint32_t windowId, std::string_view wmClass) {
    currentFocusedWindowId = windowId;
    currentFocusedWmClass = std::string{wmClass};

    if (controller.currentStage() != core::Stage::listening) {
        return;
    }

    if (targetWindowId == 0 && windowId != 0) {
        targetWindowId = windowId;
        return;
    }

    if (windowId != 0 && targetWindowId != 0 && windowId != targetWindowId) {
        applyAction(controller.handleWindowSwitch(isPipelineBusy()));
    }
}

void LinuxDesktopApp::applyAction(const core::InteractionAction& action) {
    hideAlertHudDeadline.reset();
    syncAtomicPredicateState();

    if (action.rescuePendingToClipboard || action.cancelPendingPipeline) {
        ++activeTargetGeneration;
        rescueQueuedInjectionsToClipboard();
    }

    if (action.commitBufferedAudio) {
        enqueueAudioPipelineJob(action.appendTrailingSpace, action.followUpKey,
                                action.rescuePendingToClipboard);
    } else if (action.discardBufferedAudio) {
        vadBuffer.discardUtterance();
    }

    if (action.sendFollowUpImmediately && action.followUpKey != core::FollowUpKey::none) {
        const bool useTerminalPaste =
            (controller.currentMode() == core::DictationMode::commandLine) ||
            isTerminalWmClass(currentFocusedWmClass);
        enqueueInjection({}, action.followUpKey, useTerminalPaste);
    }

    if (action.nextStage == core::Stage::listening) {
        if (!inputProxy.isStage1Active()) {
            std::string initError;
            if (!ensureMistralClientReady(initError)) {
                (void)controller.exitListening();
                syncAtomicPredicateState();
                inputProxy.stopStage1();
                stopLiveAudioCapture();
                hudVisible = false;
                hudStatusText = "Idle";
                publishHudState();
                showUserError("mesharet - Configuration Error", initError);
                return;
            }

            if (!startLiveAudioCapture(initError)) {
                (void)controller.exitListening();
                syncAtomicPredicateState();
                inputProxy.stopStage1();
                stopLiveAudioCapture();
                hudVisible = false;
                hudStatusText = "Idle";
                publishHudState();
                showUserError("mesharet - Microphone Error", initError);
                return;
            }

            if (const auto focused = dbusBridge.getFocusedWindow(); focused.has_value()) {
                targetWindowId = focused->windowId;
                currentFocusedWindowId = focused->windowId;
                currentFocusedWmClass = focused->wmClass;
                pointerOverHud = focused->pointerOverHud;
            } else {
                targetWindowId = 0;
            }
            ++activeTargetGeneration;

            if (const auto stage1Result = inputProxy.startStage1(); !stage1Result) {
                (void)controller.exitListening();
                syncAtomicPredicateState();
                inputProxy.stopStage1();
                stopLiveAudioCapture();
                hudVisible = false;
                hudStatusText = "Idle";
                publishHudState();
                showUserError("mesharet - Input Permission Error", stage1Result.error());
                return;
            }
        }

        hudVisualState = currentHudVisualState();
        hudStatusText = action.statusMessage;
        hudVisible = action.hudVisible;
    } else {
        inputProxy.stopStage1();
        stopLiveAudioCapture();
        targetWindowId = 0;
        if (action.hudVisible && action.hudTemporaryAlert) {
            hudVisualState = core::HudVisualState::clipboardAlert;
            hudStatusText = action.statusMessage;
            hudVisible = true;
            hideAlertHudDeadline = Clock::now() + hideAlertHudDelay;
        } else {
            hudVisualState = core::HudVisualState::listeningFree;
            hudStatusText = "Idle";
            hudVisible = false;
        }
    }

    syncAtomicPredicateState();
    publishHudState();
}

void LinuxDesktopApp::enqueueInjection(std::string textToInsert, core::FollowUpKey followUpKey,
                                       bool useCtrlShiftV) {
    injectionQueue.push_back(PendingInjection{
        .textToInsert = std::move(textToInsert),
        .followUpKey = followUpKey,
        .useCtrlShiftV = useCtrlShiftV,
    });
    if (!injectionInFlight) {
        startNextInjection();
    }
}

void LinuxDesktopApp::startNextInjection() {
    if (injectionQueue.empty()) {
        injectionInFlight = false;
        return;
    }

    injectionInFlight = true;
    PendingInjection& current = injectionQueue.front();

    if (!current.textToInsert.empty()) {
        restoreClipboardDeadline.reset();

        // Snapshot user's previous plain-text clipboard once per burst.
        if (!savedClipboard.has_value()) {
            ClipboardSnapshot snapshot{};
            if (const auto existing = dbusBridge.getClipboardText(); existing.has_value()) {
                if (const auto& existingText = existing.value(); existingText.has_value()) {
                    snapshot.hadText = true;
                    snapshot.text = existingText.value();
                }
            }
            savedClipboard = std::move(snapshot);
        }

        const auto setResult = dbusBridge.setClipboardText(current.textToInsert);
        if (!setResult) {
            hudStatusText = setResult.error();
            publishHudState();
            injectionQueue.pop_front();
            if (!injectionQueue.empty()) {
                nextInjectionDeadline = Clock::now() + nextInjectionDelay;
            } else {
                injectionInFlight = false;
            }
            return;
        }

        lastInjectedClipboardText = current.textToInsert;

        // For GUI apps (not terminals), tap a temporary printable key before Ctrl+V so
        // spreadsheet cells (Google Sheets, LibreOffice Calc) enter active cell-edit mode
        // (ADR-004). Otherwise Ctrl+V leaves Google Sheets in cell-selection mode where a
        // follow-up Enter opens edit mode on the same cell instead of moving down.
        const bool shouldOpenCellEditor =
            !current.useCtrlShiftV && current.textToInsert.front() != '\r' &&
            current.textToInsert.front() != '\n' && current.textToInsert.front() != '\t';
        if (shouldOpenCellEditor) {
            if (const auto openerResult = inputProxy.sendCellEditOpener();
                openerResult.has_value()) {
                current.openedCellEditor = true;
                pasteShortcutDeadline = Clock::now() + cellEditorSettleDelay;
                return;
            }
        }

        current.openedCellEditor = false;
        pasteShortcutDeadline = Clock::now() + pasteShortcutDelay;
        return;
    }

    const core::FollowUpKey followUpKey = current.followUpKey;
    injectionQueue.pop_front();
    if (followUpKey != core::FollowUpKey::none) {
        if (const auto keyResult = inputProxy.sendFollowUpKey(followUpKey); !keyResult) {
            hudStatusText = keyResult.error();
            publishHudState();
        }
    }

    if (!injectionQueue.empty()) {
        nextInjectionDeadline = Clock::now() + nextInjectionDelay;
    } else {
        injectionInFlight = false;
    }
}

void LinuxDesktopApp::handlePasteShortcutTimer() {
    pasteShortcutDeadline.reset();
    if (injectionQueue.empty()) {
        injectionInFlight = false;
        return;
    }

    const PendingInjection& current = injectionQueue.front();
    const auto pasteResult =
        inputProxy.sendPasteShortcut(current.useCtrlShiftV, current.openedCellEditor);
    if (!pasteResult) {
        hudStatusText = pasteResult.error();
        publishHudState();
        injectionQueue.pop_front();
        if (!injectionQueue.empty()) {
            nextInjectionDeadline = Clock::now() + nextInjectionDelay;
        } else {
            injectionInFlight = false;
        }
        return;
    }

    followUpKeyDeadline = Clock::now() + followUpKeyDelay;
}

void LinuxDesktopApp::handleFollowUpKeyTimer() {
    followUpKeyDeadline.reset();

    if (!injectionQueue.empty()) {
        const core::FollowUpKey followUpKey = injectionQueue.front().followUpKey;
        injectionQueue.pop_front();
        if (followUpKey != core::FollowUpKey::none) {
            if (const auto keyResult = inputProxy.sendFollowUpKey(followUpKey); !keyResult) {
                hudStatusText = keyResult.error();
                publishHudState();
            }
        }
    }

    if (!injectionQueue.empty()) {
        nextInjectionDeadline = Clock::now() + nextInjectionDelay;
    } else {
        injectionInFlight = false;
        if (savedClipboard.has_value()) {
            restoreClipboardDeadline = Clock::now() + restoreClipboardDelay;
        }
    }
}

void LinuxDesktopApp::handleNextInjectionTimer() {
    nextInjectionDeadline.reset();
    startNextInjection();
}

void LinuxDesktopApp::handleRestoreClipboardTimer() {
    restoreClipboardDeadline.reset();
    if (injectionInFlight || !injectionQueue.empty() || !savedClipboard.has_value()) {
        return;
    }

    const ClipboardSnapshot snapshot = std::move(*savedClipboard);
    savedClipboard.reset();

    // Only restore if the user has not copied something else in the meantime.
    const auto currentClip = dbusBridge.getClipboardText();
    if (!currentClip.has_value()) {
        return;
    }
    const auto& currentText = currentClip.value();
    if (!currentText.has_value() || currentText.value() != lastInjectedClipboardText) {
        return;
    }

    if (snapshot.hadText) {
        if (const auto restoreRes = dbusBridge.setClipboardText(snapshot.text); !restoreRes) {
            std::println(stderr, "Clipboard restore warning: {}", restoreRes.error());
        }
    }
}

void LinuxDesktopApp::handleHideAlertHudTimer() {
    hideAlertHudDeadline.reset();
    if (controller.currentStage() == core::Stage::idle) {
        hudVisible = false;
        hudVisualState = core::HudVisualState::listeningFree;
        hudStatusText = "Idle";
        publishHudState();
    }
}

void LinuxDesktopApp::rescueQueuedInjectionsToClipboard() {
    std::string combined;
    for (const auto& pending : injectionQueue) {
        if (!pending.textToInsert.empty()) {
            combined.append(pending.textToInsert);
        }
    }
    cancelPendingInjections();
    if (!combined.empty()) {
        if (const auto rescueRes = copyTextPermanently(combined); !rescueRes) {
            std::println(stderr, "Clipboard rescue warning: {}", rescueRes.error());
        }
    }
}

void LinuxDesktopApp::cancelPendingInjections() {
    injectionQueue.clear();
    injectionInFlight = false;
    pasteShortcutDeadline.reset();
    followUpKeyDeadline.reset();
    nextInjectionDeadline.reset();
}

std::expected<void, std::string> LinuxDesktopApp::copyTextPermanently(std::string_view text) {
    restoreClipboardDeadline.reset();
    savedClipboard.reset();
    lastInjectedClipboardText.clear();
    if (text.empty()) {
        return {};
    }
    return dbusBridge.setClipboardText(text);
}

int LinuxDesktopApp::computeNextPollTimeoutMs() const {
    int timeoutMs = dbusBridge.busTimeoutMs(250);
    const auto now = Clock::now();

    const auto consider = [&timeoutMs, now](const std::optional<Clock::time_point>& deadline) {
        if (!deadline.has_value()) {
            return;
        }
        if (*deadline <= now) {
            timeoutMs = 0;
            return;
        }
        const auto remainingMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(*deadline - now).count();
        timeoutMs = std::min(timeoutMs, static_cast<int>(remainingMs));
    };

    consider(pasteShortcutDeadline);
    consider(followUpKeyDeadline);
    consider(nextInjectionDeadline);
    consider(restoreClipboardDeadline);
    consider(hideAlertHudDeadline);

    return std::max(0, timeoutMs);
}

void LinuxDesktopApp::processExpiredTimers() {
    const auto now = Clock::now();

    if (pasteShortcutDeadline.has_value() && *pasteShortcutDeadline <= now) {
        handlePasteShortcutTimer();
    }
    if (followUpKeyDeadline.has_value() && *followUpKeyDeadline <= now) {
        handleFollowUpKeyTimer();
    }
    if (nextInjectionDeadline.has_value() && *nextInjectionDeadline <= now) {
        handleNextInjectionTimer();
    }
    if (restoreClipboardDeadline.has_value() && *restoreClipboardDeadline <= now) {
        handleRestoreClipboardTimer();
    }
    if (hideAlertHudDeadline.has_value() && *hideAlertHudDeadline <= now) {
        handleHideAlertHudTimer();
    }
}

std::unique_ptr<IDesktopApp> createDesktopApp(core::InteractionConfig config) {
    return std::make_unique<LinuxDesktopApp>(config);
}

} // namespace mesharet::platform
