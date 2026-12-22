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

#include "platform/windows/windowsDesktopApp.hpp"

#include "core/licenseInfo.hpp"
#include "core/userConfig.hpp"
#include "core/versionInfo.hpp"
#include "core/wavEncoder.hpp"
#include "platform/autostart.hpp"
#include "platform/httpClientFactory.hpp"
#include "platform/windows/resource.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <commctrl.h>
#include <shellapi.h>

#include <format>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace mesharet::platform {

namespace {

constexpr wchar_t hiddenWindowClassName[] = L"KategoryMesharetHiddenWindow";
constexpr wchar_t configDialogClassName[] = L"KategoryMesharetConfigDialog";
constexpr wchar_t singleInstanceMutexName[] = L"Local\\Kategory.mesharet.SingleInstance";

constexpr UINT trayIconId = 1;
constexpr int hotkeyToggleListeningId = 1;

constexpr UINT wmTrayCallback = WM_APP + 1;
constexpr UINT wmControlKeyAction = WM_APP + 2;
constexpr UINT wmUiAction = WM_APP + 3;
constexpr UINT wmSpeechDetected = WM_APP + 5;
constexpr UINT wmSameWindowClick = WM_APP + 6;
constexpr UINT wmWindowSwitchDetected = WM_APP + 7;
constexpr UINT wmPipelineResult = WM_APP + 8;
constexpr UINT wmStartupConfigCheck = WM_APP + 10;

constexpr UINT_PTR timerPasteRemainderId = 1;
constexpr UINT_PTR timerFollowUpId = 2;
constexpr UINT_PTR timerNextInjectionId = 3;
constexpr UINT_PTR timerRestoreClipboardId = 4;
constexpr UINT_PTR timerHideAlertHudId = 5;

constexpr UINT pasteRemainderDelayMs = 25;
constexpr UINT followUpDelayMs = 45;
constexpr UINT nextInjectionDelayMs = 20;
constexpr UINT restoreClipboardDelayMs = 300;
constexpr UINT hideAlertHudDelayMs = 2500;
constexpr std::uint64_t trayDebounceAfterAutoExitMs = 350;

constexpr UINT menuActionBaseId = 1001;

constexpr int configEditApiKeyId = 2001;
constexpr int configCheckShowKeyId = 2002;

HRESULT CALLBACK aboutTaskDialogCallback(HWND hwnd, UINT notification, WPARAM /*wParam*/,
                                         LPARAM lParam, LONG_PTR /*refData*/) {
    if (notification == TDN_HYPERLINK_CLICKED && lParam != 0) {
        const auto* url = reinterpret_cast<const wchar_t*>(lParam);
        ShellExecuteW(hwnd, L"open", url, nullptr, nullptr, SW_SHOWNORMAL);
    }
    return S_OK;
}

[[nodiscard]] bool isKeyDown(int virtualKey) {
    return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

[[nodiscard]] std::optional<core::ControlKey> mapToControlKey(DWORD virtualKey) {
    const bool ctrlDown = isKeyDown(VK_CONTROL);
    const bool altDown = isKeyDown(VK_MENU);
    const bool winDown = isKeyDown(VK_LWIN) || isKeyDown(VK_RWIN);
    const bool shiftDown = isKeyDown(VK_SHIFT);

    // Never intercept system or application shortcuts involving Ctrl, Alt, or Win.
    if (ctrlDown || altDown || winDown) {
        return std::nullopt;
    }

    // Covers both main Enter and Numpad Enter (both report VK_RETURN).
    if (virtualKey == VK_RETURN) {
        return shiftDown ? core::ControlKey::shiftEnter : core::ControlKey::enter;
    }

    if (shiftDown) {
        return std::nullopt;
    }

    switch (virtualKey) {
        case VK_SPACE:
            return core::ControlKey::space;
        case VK_TAB:
            return core::ControlKey::tab;
        case VK_BACK:
            return core::ControlKey::backspace;
        case VK_UP:
            return core::ControlKey::arrowUp;
        case VK_DOWN:
            return core::ControlKey::arrowDown;
        case VK_LEFT:
            return core::ControlKey::arrowLeft;
        case VK_RIGHT:
            return core::ControlKey::arrowRight;
        case VK_ESCAPE:
            return core::ControlKey::escape;
        default:
            return std::nullopt;
    }
}

[[nodiscard]] bool isModifierVirtualKey(DWORD virtualKey) {
    switch (virtualKey) {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] HWND rootWindowOf(HWND hwnd) {
    if (hwnd == nullptr) {
        return nullptr;
    }
    HWND root = GetAncestor(hwnd, GA_ROOT);
    return (root != nullptr) ? root : hwnd;
}

[[nodiscard]] std::wstring utf8ToWide(std::string_view input) {
    if (input.empty()) {
        return {};
    }

    const int requiredSize =
        MultiByteToWideChar(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), nullptr, 0);
    if (requiredSize <= 0) {
        return {};
    }

    std::wstring output(static_cast<std::size_t>(requiredSize), L'\0');
    const int written = MultiByteToWideChar(
        CP_UTF8, 0, input.data(), static_cast<int>(input.size()), output.data(), requiredSize);
    if (written <= 0) {
        return {};
    }
    return output;
}

[[nodiscard]] std::string wideToUtf8(std::wstring_view input) {
    if (input.empty()) {
        return {};
    }

    const int requiredSize = WideCharToMultiByte(
        CP_UTF8, 0, input.data(), static_cast<int>(input.size()), nullptr, 0, nullptr, nullptr);
    if (requiredSize <= 0) {
        return {};
    }

    std::string output(static_cast<std::size_t>(requiredSize), '\0');
    const int written =
        WideCharToMultiByte(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), output.data(),
                            requiredSize, nullptr, nullptr);
    if (written <= 0) {
        return {};
    }
    return output;
}

[[nodiscard]] int scaleForDpi(int logicalPx, UINT dpi) {
    return MulDiv(logicalPx, static_cast<int>(dpi), 96);
}

// Brings a modal dialog visibly to the foreground even when Windows' foreground lock blocks a plain
// SetForegroundWindow() call (for example, right after msiexec finishes launching mesharet.exe).
void bringDialogToForeground(HWND dialogHwnd) {
    if (dialogHwnd == nullptr) {
        return;
    }

    // Temporarily promote to TOPMOST and back to NOTOPMOST so the dialog is raised above other
    // normal windows even if the foreground lock is held by a closing installer window.
    SetWindowPos(dialogHwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetWindowPos(dialogHwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);

    const HWND foregroundHwnd = GetForegroundWindow();
    const DWORD currentThreadId = GetCurrentThreadId();
    const DWORD foregroundThreadId =
        (foregroundHwnd != nullptr) ? GetWindowThreadProcessId(foregroundHwnd, nullptr) : 0;

    bool attached = false;
    if (foregroundThreadId != 0 && foregroundThreadId != currentThreadId) {
        attached = (AttachThreadInput(foregroundThreadId, currentThreadId, TRUE) != FALSE);
    }

    BringWindowToTop(dialogHwnd);
    SetForegroundWindow(dialogHwnd);
    SetActiveWindow(dialogHwnd);

    if (attached) {
        AttachThreadInput(foregroundThreadId, currentThreadId, FALSE);
    }
}

struct ConfigDialogState {
    HWND editApiKey{nullptr};
    HWND checkShowKey{nullptr};
    HFONT uiFont{nullptr};
    bool deferOnCancel{false};
    bool saved{false};
    bool closed{false};
    std::string apiKeyUtf8;
};

LRESULT CALLBACK configDialogWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* createStruct = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(createStruct->lpCreateParams));
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    auto* state = reinterpret_cast<ConfigDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (state == nullptr) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    switch (message) {
        case WM_COMMAND: {
            const int controlId = LOWORD(wParam);
            const int notifyCode = HIWORD(wParam);
            if (controlId == configCheckShowKeyId && notifyCode == BN_CLICKED &&
                state->editApiKey != nullptr && state->checkShowKey != nullptr) {
                const bool showPlain =
                    (SendMessageW(state->checkShowKey, BM_GETCHECK, 0, 0) == BST_CHECKED);
                SendMessageW(state->editApiKey, EM_SETPASSWORDCHAR,
                             showPlain ? 0 : static_cast<WPARAM>(0x25CF), 0);
                InvalidateRect(state->editApiKey, nullptr, TRUE);
                return 0;
            }
            if (controlId == IDOK) {
                if (state->editApiKey != nullptr) {
                    const int textLen = GetWindowTextLengthW(state->editApiKey);
                    std::wstring wideKey(static_cast<std::size_t>(textLen) + 1U, L'\0');
                    const int copied = GetWindowTextW(state->editApiKey, wideKey.data(),
                                                      static_cast<int>(wideKey.size()));
                    wideKey.resize(static_cast<std::size_t>(copied > 0 ? copied : 0));
                    state->apiKeyUtf8 = wideToUtf8(wideKey);
                }

                const auto saveResult =
                    core::saveUserConfig(core::UserConfig{.mistralApiKey = state->apiKeyUtf8});
                if (!saveResult) {
                    const std::wstring wideErr = utf8ToWide(saveResult.error());
                    MessageBoxW(hwnd, wideErr.c_str(), L"Mesharet - Configuration Error",
                                MB_OK | MB_ICONERROR);
                    return 0;
                }

                state->saved = true;
                state->closed = true;
                DestroyWindow(hwnd);
                return 0;
            }
            if (controlId == IDCANCEL) {
                if (state->deferOnCancel) {
                    (void)core::saveApiKeyPromptDeferred(true);
                }
                state->saved = false;
                state->closed = true;
                DestroyWindow(hwnd);
                return 0;
            }
            return 0;
        }
        case WM_CLOSE:
            state->saved = false;
            state->closed = true;
            DestroyWindow(hwnd);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

void copyWideStringTruncated(wchar_t* destination, std::size_t destinationCapacity,
                             const wchar_t* source) {
    if (destinationCapacity == 0) {
        return;
    }

    std::size_t index = 0;
    while (index + 1 < destinationCapacity && source[index] != L'\0') {
        destination[index] = source[index];
        ++index;
    }
    destination[index] = L'\0';
}

[[nodiscard]] std::string formatTimingSummary(const core::DictationResult& result) {
    if (result.usedRevisionLlm) {
        return "Inserted (STT " + std::to_string(result.transcriptionMs) + " ms, LLM " +
               std::to_string(result.revisionMs) + " ms)";
    }
    return "Inserted (STT " + std::to_string(result.transcriptionMs) + " ms)";
}

} // namespace

WindowsDesktopApp* WindowsDesktopApp::activeInstance = nullptr;

WindowsDesktopApp::WindowsDesktopApp(core::InteractionConfig config)
    : controller(std::move(config)),
      audioCapture(createAudioCapture(core::defaultAudioSampleRateHz, core::defaultAudioChannels)),
      httpClient(createHttpClient()) {}

WindowsDesktopApp::~WindowsDesktopApp() {
    cleanup();
}

std::expected<void, std::string> WindowsDesktopApp::run() {
    singleInstanceMutex = CreateMutexW(nullptr, FALSE, singleInstanceMutexName);
    if (singleInstanceMutex == nullptr) {
        return std::unexpected(std::string{"Failed to create single-instance mutex."});
    }
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr,
                    L"mesharet is already running in the system tray.\n\n"
                    L"Press Ctrl+Shift+H to toggle listening mode.",
                    L"mesharet", MB_OK | MB_ICONINFORMATION);
        cleanup();
        return {};
    }

    HINSTANCE instance = GetModuleHandleW(nullptr);
    taskbarCreatedMessage = RegisterWindowMessageW(L"TaskbarCreated");

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(WNDCLASSEXW);
    windowClass.lpfnWndProc = &WindowsDesktopApp::windowProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = hiddenWindowClassName;

    if (RegisterClassExW(&windowClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        cleanup();
        return std::unexpected(std::string{"Failed to register tray message window class."});
    }

    messageWindow = CreateWindowExW(0, hiddenWindowClassName, L"mesharet", 0, 0, 0, 0, 0, nullptr,
                                    nullptr, instance, this);
    if (messageWindow == nullptr) {
        cleanup();
        return std::unexpected(std::string{"Failed to create tray message window."});
    }

    trayIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_MESHARET_APP),
                                             IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                             GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    if (trayIcon != nullptr) {
        ownsTrayIcon = true;
    } else {
        trayIcon = LoadIconW(nullptr, IDI_APPLICATION);
        ownsTrayIcon = false;
    }

    const auto hudResult = miniHud.create([this](std::string actionId) {
        pendingUiActions.push_back(std::move(actionId));
        if (messageWindow != nullptr) {
            PostMessageW(messageWindow, wmUiAction, 0, 0);
        }
    });
    if (!hudResult) {
        cleanup();
        return std::unexpected(hudResult.error());
    }

    if (!addTrayIcon(true)) {
        cleanup();
        return std::unexpected(std::string{"Failed to add mesharet icon to Windows system tray."});
    }

    if (RegisterHotKey(messageWindow, hotkeyToggleListeningId,
                       MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT, 'H') == 0) {
        cleanup();
        return std::unexpected(std::string{
            "Failed to register global hotkey Ctrl+Shift+H (already in use by another app)."});
    }

    if (const auto loadedCfg = core::loadUserConfig(); loadedCfg) {
        promptAmendment.loadSavedAmendment(loadedCfg->promptAmendment);
        pipelineConfig.adHocContextPrompt = promptAmendment.currentAmendment();
    }

    startPipelineWorker();
    activeInstance = this;
    PostMessageW(messageWindow, wmStartupConfigCheck, 0, 0);

    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    cleanup();
    return {};
}

void WindowsDesktopApp::cleanup() {
    uninstallStage1Hooks();
    stopLiveAudioCapture();
    stopPipelineWorker();

    if (activeInstance == this) {
        activeInstance = nullptr;
    }

    cancelPendingInjections();
    miniHud.destroy();

    if (messageWindow != nullptr) {
        KillTimer(messageWindow, timerRestoreClipboardId);
        KillTimer(messageWindow, timerHideAlertHudId);
        if (textInjector.hasPendingClipboardRestore()) {
            textInjector.restoreClipboardIfUnchanged(messageWindow);
        }
        UnregisterHotKey(messageWindow, hotkeyToggleListeningId);
        removeTrayIcon();
        DestroyWindow(messageWindow);
        messageWindow = nullptr;
    }

    if (trayIcon != nullptr) {
        if (ownsTrayIcon) {
            DestroyIcon(trayIcon);
        }
        trayIcon = nullptr;
        ownsTrayIcon = false;
    }

    if (singleInstanceMutex != nullptr) {
        CloseHandle(singleInstanceMutex);
        singleInstanceMutex = nullptr;
    }
}

bool WindowsDesktopApp::addTrayIcon(bool showStartupBalloon) {
    if (messageWindow == nullptr) {
        return false;
    }

    NOTIFYICONDATAW iconData{};
    iconData.cbSize = sizeof(NOTIFYICONDATAW);
    iconData.hWnd = messageWindow;
    iconData.uID = trayIconId;
    iconData.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    iconData.uCallbackMessage = wmTrayCallback;
    iconData.hIcon = trayIcon;
    copyWideStringTruncated(iconData.szTip, sizeof(iconData.szTip) / sizeof(wchar_t),
                            L"mesharet - Idle (Ctrl+Shift+H to listen)");

    if (showStartupBalloon) {
        iconData.uFlags |= NIF_INFO;
        iconData.dwInfoFlags = NIIF_INFO;
        copyWideStringTruncated(iconData.szInfoTitle,
                                sizeof(iconData.szInfoTitle) / sizeof(wchar_t), L"mesharet ready");
        copyWideStringTruncated(
            iconData.szInfo, sizeof(iconData.szInfo) / sizeof(wchar_t),
            L"Press Ctrl+Shift+H to start listening. Speak, then press Space, Enter, Tab, or "
            L"Arrows.");
    }

    trayIconAdded = (Shell_NotifyIconW(NIM_ADD, &iconData) != FALSE);
    return trayIconAdded;
}

void WindowsDesktopApp::updateTrayTooltip() {
    if (!trayIconAdded || messageWindow == nullptr) {
        return;
    }

    NOTIFYICONDATAW iconData{};
    iconData.cbSize = sizeof(NOTIFYICONDATAW);
    iconData.hWnd = messageWindow;
    iconData.uID = trayIconId;
    iconData.uFlags = NIF_TIP;

    const wchar_t* tooltip = L"mesharet - Idle (Ctrl+Shift+H to listen)";
    if (controller.currentStage() == core::Stage::listening) {
        if (controller.hasSpeech()) {
            tooltip = L"mesharet - Speech buffered (Space/Enter/Tab/Arrows or Esc)";
        } else if (inFlightPipelineJobs.load(std::memory_order_acquire) > 0) {
            tooltip = L"mesharet - Processing speech via Mistral...";
        } else {
            tooltip = L"mesharet - Listening (speak or type freely)";
        }
    }
    copyWideStringTruncated(iconData.szTip, sizeof(iconData.szTip) / sizeof(wchar_t), tooltip);

    Shell_NotifyIconW(NIM_MODIFY, &iconData);
}

void WindowsDesktopApp::removeTrayIcon() {
    if (!trayIconAdded || messageWindow == nullptr) {
        return;
    }

    NOTIFYICONDATAW iconData{};
    iconData.cbSize = sizeof(NOTIFYICONDATAW);
    iconData.hWnd = messageWindow;
    iconData.uID = trayIconId;
    Shell_NotifyIconW(NIM_DELETE, &iconData);
    trayIconAdded = false;
}

void WindowsDesktopApp::showTrayContextMenu() {
    if (messageWindow == nullptr) {
        return;
    }

    // Temporarily pause Stage 1 hooks while the tray context menu is open so menu navigation works
    // cleanly without triggering focus/click safety nets.
    const bool hooksWereInstalled = (keyboardHook != nullptr);
    if (hooksWereInstalled) {
        uninstallStage1Hooks();
    }

    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) {
        if (hooksWereInstalled && controller.currentStage() == core::Stage::listening) {
            (void)installStage1Hooks();
        }
        return;
    }

    const core::TrayMenuSpec menuSpec = core::buildTrayMenuSpec(
        controller.currentStage(), controller.currentMode(), isAutostartEnabled());
    activeTrayMenuActions.clear();
    activeTrayMenuActions.reserve(menuSpec.items.size());

    for (const auto& item : menuSpec.items) {
        if (item.kind == core::TrayMenuItemKind::separator) {
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            continue;
        }
        const UINT cmdId = menuActionBaseId + static_cast<UINT>(activeTrayMenuActions.size());
        activeTrayMenuActions.push_back(item.actionId);

        UINT flags = MF_STRING;
        if (item.checked) {
            flags |= MF_CHECKED;
        }
        if (!item.enabled) {
            flags |= MF_GRAYED;
        }
        const std::wstring wideLabel = utf8ToWide(item.label);
        AppendMenuW(menu, flags, cmdId, wideLabel.c_str());
    }

    POINT cursorPos{};
    GetCursorPos(&cursorPos);
    SetForegroundWindow(messageWindow);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, cursorPos.x,
                   cursorPos.y, 0, messageWindow, nullptr);
    PostMessageW(messageWindow, WM_NULL, 0, 0);
    DestroyMenu(menu);

    if (controller.currentStage() == core::Stage::listening && keyboardHook == nullptr) {
        (void)installStage1Hooks();
    }
}

void WindowsDesktopApp::handleUiAction(std::string_view actionId, std::string_view payload) {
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
                const std::wstring wideErr = utf8ToWide(result.error());
                MessageBoxW(nullptr, wideErr.c_str(), L"Mesharet - Autostart Error",
                            MB_OK | MB_ICONERROR);
            }
            return;
        }
        case core::UiActionKind::openConfig:
            (void)showConfigDialog();
            return;
        case core::UiActionKind::showAbout:
            showAboutDialog();
            return;
        case core::UiActionKind::quit:
            PostQuitMessage(0);
            return;
        case core::UiActionKind::promptClick: {
            const auto promptState = promptAmendment.state();
            if (promptState == core::PromptAmendmentState::empty) {
                if (promptAmendment.beginRecording()) {
                    updateHud(false, currentHudVisualState(),
                              "Recording context prompt (click Ctx to finish, Esc to cancel)");
                }
            } else if (promptState == core::PromptAmendmentState::recording) {
                auto samples = promptAmendment.finishRecordingForProcessing();
                if (!samples) {
                    updateHud(false, currentHudVisualState(), samples.error());
                } else {
                    updateHud(false, currentHudVisualState(), "Processing context prompt...");
                    enqueuePromptAmendmentJob(std::move(*samples));
                }
            } else if (promptState == core::PromptAmendmentState::active) {
                showTextEditDialog(
                    core::buildPromptAmendmentDialogSpec(promptAmendment.currentAmendment()));
            }
            return;
        }
        case core::UiActionKind::promptAbort:
            if (promptAmendment.abortRecording()) {
                updateHud(false, currentHudVisualState(), "Context prompt recording cancelled");
            }
            return;
        case core::UiActionKind::promptSave: {
            promptAmendment.setAmendment(payload);
            const std::string saved = promptAmendment.currentAmendment();
            if (const auto res = core::savePromptAmendment(saved); !res) {
                const std::wstring wideErr = utf8ToWide(res.error());
                MessageBoxW(nullptr, wideErr.c_str(), L"Mesharet - Prompt Amendment Error",
                            MB_OK | MB_ICONERROR);
            }
            syncPromptAmendmentToClient();
            if (controller.currentStage() == core::Stage::listening) {
                updateHud(false, currentHudVisualState(),
                          saved.empty() ? "Context prompt cleared" : "Context prompt updated");
            }
            return;
        }
        case core::UiActionKind::promptRerecord:
            if (promptAmendment.beginRecording()) {
                updateHud(false, currentHudVisualState(),
                          "Recording context prompt (click Ctx to finish, Esc to cancel)");
            }
            return;
        case core::UiActionKind::promptClear:
            promptAmendment.clearAmendment();
            if (const auto res = core::savePromptAmendment({}); !res) {
                const std::wstring wideErr = utf8ToWide(res.error());
                MessageBoxW(nullptr, wideErr.c_str(), L"Mesharet - Prompt Amendment Error",
                            MB_OK | MB_ICONERROR);
            }
            syncPromptAmendmentToClient();
            if (controller.currentStage() == core::Stage::listening) {
                updateHud(false, currentHudVisualState(), "Context prompt deleted");
            }
            return;
    }
}

void WindowsDesktopApp::drainPendingUiActions() {
    while (!pendingUiActions.empty()) {
        std::string actionId = std::move(pendingUiActions.front());
        pendingUiActions.pop_front();
        handleUiAction(actionId);
    }
}

void WindowsDesktopApp::updateHud(bool showWindow, core::HudVisualState state,
                                  std::string_view statusText) {
    core::HudSnapshot snapshot = core::buildHudSnapshot(
        state, controller.currentMode(), statusText, true, promptAmendment.state(),
        promptAmendment.currentAmendment());
    if (showWindow) {
        miniHud.show(std::move(snapshot));
    } else {
        miniHud.update(std::move(snapshot));
    }
}

void WindowsDesktopApp::syncPromptAmendmentToClient() {
    pipelineConfig.adHocContextPrompt = promptAmendment.currentAmendment();
    if (mistralClient != nullptr) {
        mistralClient->setAdHocContextPrompt(pipelineConfig.adHocContextPrompt);
    }
}

void WindowsDesktopApp::showTextEditDialog(const core::TextEditDialogSpec& spec) {
    if (textEditDialogOpen) {
        return;
    }
    textEditDialogOpen = true;

    const bool hooksWereInstalled = (keyboardHook != nullptr);
    if (hooksWereInstalled) {
        uninstallStage1Hooks();
    }

    struct DialogState {
        const core::TextEditDialogSpec* spec{nullptr};
        HWND editHandle{nullptr};
        int chosenButtonIndex{-1};
        std::string editedText;
        bool done{false};
    };

    constexpr wchar_t dialogClassName[] = L"KategoryMesharetTextEditDialog";
    constexpr int editControlId = 3001;
    constexpr int buttonBaseId = 3100;

    auto dialogProc = [](HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) -> LRESULT {
        if (message == WM_NCCREATE) {
            const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
        auto* state = reinterpret_cast<DialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (state == nullptr) {
            return DefWindowProcW(hwnd, message, wParam, lParam);
        }
        switch (message) {
            case WM_COMMAND: {
                const int cmdId = LOWORD(wParam);
                if (cmdId >= buttonBaseId && state->spec != nullptr) {
                    const std::size_t idx = static_cast<std::size_t>(cmdId - buttonBaseId);
                    if (idx < state->spec->buttons.size()) {
                        state->chosenButtonIndex = static_cast<int>(idx);
                        if (state->editHandle != nullptr) {
                            const int len = GetWindowTextLengthW(state->editHandle);
                            if (len > 0) {
                                std::wstring wideBuf(static_cast<std::size_t>(len) + 1U, L'\0');
                                GetWindowTextW(state->editHandle, wideBuf.data(), len + 1);
                                wideBuf.resize(static_cast<std::size_t>(len));
                                const int utf8Len = WideCharToMultiByte(
                                    CP_UTF8, 0, wideBuf.data(), static_cast<int>(wideBuf.size()),
                                    nullptr, 0, nullptr, nullptr);
                                if (utf8Len > 0) {
                                    state->editedText.resize(static_cast<std::size_t>(utf8Len));
                                    WideCharToMultiByte(CP_UTF8, 0, wideBuf.data(),
                                                        static_cast<int>(wideBuf.size()),
                                                        state->editedText.data(), utf8Len, nullptr,
                                                        nullptr);
                                }
                            }
                        }
                        state->done = true;
                        DestroyWindow(hwnd);
                        return 0;
                    }
                }
                if (cmdId == IDCANCEL) {
                    state->done = true;
                    DestroyWindow(hwnd);
                    return 0;
                }
                return 0;
            }
            case WM_CLOSE:
                state->done = true;
                DestroyWindow(hwnd);
                return 0;
            default:
                return DefWindowProcW(hwnd, message, wParam, lParam);
        }
    };

    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = dialogProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = dialogClassName;
    RegisterClassExW(&wc);

    DialogState state{.spec = &spec};
    const int dialogWidth = 520;
    const int dialogHeight = 300;
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);
    const int posX = (screenW - dialogWidth) / 2;
    const int posY = (screenH - dialogHeight) / 2;

    const std::wstring wideTitle = utf8ToWide(spec.title);
    HWND dlg = CreateWindowExW(WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, dialogClassName,
                               wideTitle.c_str(), WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, posX,
                               posY, dialogWidth, dialogHeight, nullptr, nullptr, instance, &state);
    if (dlg != nullptr) {
        HFONT uiFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                   OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                   DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        RECT client{};
        GetClientRect(dlg, &client);
        const int pad = 14;
        const int innerW = (client.right - client.left) - (2 * pad);
        int cursorY = pad;

        if (!spec.description.empty()) {
            const std::wstring wideDesc = utf8ToWide(spec.description);
            HWND descLabel =
                CreateWindowExW(0, L"STATIC", wideDesc.c_str(), WS_CHILD | WS_VISIBLE | SS_LEFT,
                                pad, cursorY, innerW, 36, dlg, nullptr, instance, nullptr);
            SendMessageW(descLabel, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
            cursorY += 42;
        }

        const int buttonHeight = 30;
        const int editHeight = std::max<int>(
            80, static_cast<int>(client.bottom - client.top) - cursorY - buttonHeight - (2 * pad));
        const std::wstring wideText = utf8ToWide(spec.text);
        state.editHandle = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", wideText.c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_LEFT | ES_MULTILINE |
                ES_AUTOVSCROLL | ES_WANTRETURN,
            pad, cursorY, innerW, editHeight, dlg,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(editControlId)), instance, nullptr);
        SendMessageW(state.editHandle, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);

        const int buttonY = cursorY + editHeight + pad;
        const int buttonWidth = 92;
        const int buttonGap = 8;
        int buttonX = (client.right - client.left) - pad;
        for (std::size_t rev = spec.buttons.size(); rev > 0; --rev) {
            const std::size_t idx = rev - 1U;
            buttonX -= buttonWidth;
            const std::wstring wideBtn = utf8ToWide(spec.buttons[idx].label);
            const DWORD btnStyle =
                WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                (spec.buttons[idx].isDefault ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
            HWND btnHandle = CreateWindowExW(
                0, L"BUTTON", wideBtn.c_str(), btnStyle, buttonX, buttonY, buttonWidth,
                buttonHeight, dlg,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(buttonBaseId + static_cast<int>(idx))),
                instance, nullptr);
            SendMessageW(btnHandle, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
            buttonX -= buttonGap;
        }

        ShowWindow(dlg, SW_SHOW);
        SetForegroundWindow(dlg);
        SetFocus(state.editHandle);

        MSG msg{};
        while (!state.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_KEYDOWN && msg.wParam == VK_ESCAPE) {
                state.done = true;
                DestroyWindow(dlg);
                break;
            }
            if (!IsDialogMessageW(dlg, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        DeleteObject(uiFont);
    }

    textEditDialogOpen = false;
    if (hooksWereInstalled && controller.currentStage() == core::Stage::listening &&
        keyboardHook == nullptr) {
        (void)installStage1Hooks();
    }

    if (state.chosenButtonIndex >= 0 &&
        static_cast<std::size_t>(state.chosenButtonIndex) < spec.buttons.size()) {
        const auto& btn = spec.buttons[static_cast<std::size_t>(state.chosenButtonIndex)];
        if (!btn.actionId.empty()) {
            handleUiAction(btn.actionId, btn.submitsText ? std::string_view{state.editedText}
                                                         : std::string_view{});
        }
    }
}

void WindowsDesktopApp::enqueuePromptAmendmentJob(std::vector<std::int16_t> samples) {
    if (samples.empty()) {
        promptAmendment.failProcessing();
        return;
    }

    std::string clientError;
    if (!ensureMistralClientReady(clientError)) {
        promptAmendment.failProcessing();
        updateHud(false, currentHudVisualState(), clientError);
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

void WindowsDesktopApp::invalidateMistralClient() {
    mistralClient.reset();
}

bool WindowsDesktopApp::showConfigDialog(ConfigPromptMode promptMode) {
    if (configDialogOpen) {
        return false;
    }
    configDialogOpen = true;

    const bool hooksWereInstalled = (keyboardHook != nullptr);
    if (hooksWereInstalled) {
        uninstallStage1Hooks();
    }

    const auto configPathResult = core::defaultConfigFilePath();
    const auto loadedConfig = core::loadUserConfig();
    const std::string initialKey = loadedConfig ? loadedConfig->mistralApiKey : std::string{};
    const bool envOverrideActive = core::readEnvMistralApiKey().has_value();

    HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW dialogClass{};
    dialogClass.cbSize = sizeof(WNDCLASSEXW);
    dialogClass.lpfnWndProc = &configDialogWndProc;
    dialogClass.hInstance = instance;
    dialogClass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(IDI_MESHARET_APP));
    dialogClass.hIconSm = trayIcon;
    dialogClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    dialogClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    dialogClass.lpszClassName = configDialogClassName;
    if (RegisterClassExW(&dialogClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        configDialogOpen = false;
        if (hooksWereInstalled && controller.currentStage() == core::Stage::listening &&
            keyboardHook == nullptr) {
            (void)installStage1Hooks();
        }
        return false;
    }

    const bool hasPromptBanner = (promptMode != ConfigPromptMode::manual);
    const wchar_t* dialogTitle = L"Mesharet - Configuration";
    const wchar_t* bannerText = nullptr;
    const wchar_t* cancelButtonLabel = L"Cancel";
    if (promptMode == ConfigPromptMode::startupPrompt) {
        dialogTitle = L"Mesharet - Setup";
        bannerText =
            L"Welcome to Mesharet! Enter your Mistral API key to enable voice dictation, or click "
            L"Later to configure it when you're ready.";
        cancelButtonLabel = L"Later";
    } else if (promptMode == ConfigPromptMode::usageAttemptPrompt) {
        dialogTitle = L"Mesharet - API Key Required";
        bannerText =
            L"A Mistral API key is required before starting dictation. Enter your key below to "
            L"continue.";
    }

    const UINT dpi = GetDpiForSystem();
    const int clientWidth = scaleForDpi(480, dpi);
    const int baseHeight = envOverrideActive ? 228 : 196;
    const int clientHeight = scaleForDpi(baseHeight + (hasPromptBanner ? 44 : 0), dpi);

    DWORD windowStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    RECT windowRect{0, 0, clientWidth, clientHeight};
    AdjustWindowRectExForDpi(&windowRect, windowStyle, FALSE, WS_EX_DLGMODALFRAME, dpi);
    const int totalWidth = windowRect.right - windowRect.left;
    const int totalHeight = windowRect.bottom - windowRect.top;

    RECT workArea{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    const int posX = workArea.left + ((workArea.right - workArea.left) - totalWidth) / 2;
    const int posY = workArea.top + ((workArea.bottom - workArea.top) - totalHeight) / 2;

    ConfigDialogState state{};
    state.deferOnCancel = (promptMode == ConfigPromptMode::startupPrompt);
    HWND dialogHwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, configDialogClassName, dialogTitle,
                                      windowStyle, posX, posY, totalWidth, totalHeight, nullptr,
                                      nullptr, instance, &state);
    if (dialogHwnd != nullptr) {
        NONCLIENTMETRICSW ncm{};
        ncm.cbSize = sizeof(NONCLIENTMETRICSW);
        if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi) != 0) {
            state.uiFont = CreateFontIndirectW(&ncm.lfMessageFont);
        }
        HFONT controlFont =
            (state.uiFont != nullptr) ? state.uiFont : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));

        const int margin = scaleForDpi(16, dpi);
        const int contentWidth = clientWidth - (2 * margin);
        int y = margin;

        if (hasPromptBanner && bannerText != nullptr) {
            HWND labelBanner = CreateWindowExW(0, L"STATIC", bannerText, WS_CHILD | WS_VISIBLE,
                                               margin, y, contentWidth, scaleForDpi(36, dpi),
                                               dialogHwnd, nullptr, instance, nullptr);
            SendMessageW(labelBanner, WM_SETFONT, reinterpret_cast<WPARAM>(controlFont), TRUE);
            y += scaleForDpi(44, dpi);
        }

        HWND labelApiKey = CreateWindowExW(0, L"STATIC", L"Mistral API Key:",
                                           WS_CHILD | WS_VISIBLE, margin, y, contentWidth,
                                           scaleForDpi(20, dpi), dialogHwnd, nullptr, instance,
                                           nullptr);
        SendMessageW(labelApiKey, WM_SETFONT, reinterpret_cast<WPARAM>(controlFont), TRUE);
        y += scaleForDpi(24, dpi);

        state.editApiKey = CreateWindowExW(
            WS_EX_CLIENTEDGE, L"EDIT", utf8ToWide(initialKey).c_str(),
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | ES_PASSWORD, margin, y,
            contentWidth, scaleForDpi(26, dpi), dialogHwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(configEditApiKeyId)), instance, nullptr);
        SendMessageW(state.editApiKey, WM_SETFONT, reinterpret_cast<WPARAM>(controlFont), TRUE);
        SendMessageW(state.editApiKey, EM_SETPASSWORDCHAR, static_cast<WPARAM>(0x25CF), 0);
        y += scaleForDpi(32, dpi);

        state.checkShowKey = CreateWindowExW(
            0, L"BUTTON", L"Show API key",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX, margin, y, scaleForDpi(160, dpi),
            scaleForDpi(20, dpi), dialogHwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(configCheckShowKeyId)), instance, nullptr);
        SendMessageW(state.checkShowKey, WM_SETFONT, reinterpret_cast<WPARAM>(controlFont), TRUE);
        y += scaleForDpi(28, dpi);

        std::string infoText = "Config file: " +
                               (configPathResult ? configPathResult->string() : configPathResult.error());
        if (envOverrideActive) {
            infoText +=
                "\r\nNote: MISTRAL_API_KEY environment variable is currently set and overrides "
                "the saved key.";
        }
        const int infoHeight = scaleForDpi(envOverrideActive ? 54 : 30, dpi);
        HWND labelInfo = CreateWindowExW(0, L"STATIC", utf8ToWide(infoText).c_str(),
                                         WS_CHILD | WS_VISIBLE, margin, y, contentWidth,
                                         infoHeight, dialogHwnd, nullptr, instance, nullptr);
        SendMessageW(labelInfo, WM_SETFONT, reinterpret_cast<WPARAM>(controlFont), TRUE);

        const int buttonWidth = scaleForDpi(88, dpi);
        const int buttonHeight = scaleForDpi(28, dpi);
        const int buttonGap = scaleForDpi(8, dpi);
        const int buttonY = clientHeight - margin - buttonHeight;
        const int cancelX = clientWidth - margin - buttonWidth;
        const int saveX = cancelX - buttonGap - buttonWidth;

        HWND saveButton = CreateWindowExW(
            0, L"BUTTON", L"Save", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, saveX,
            buttonY, buttonWidth, buttonHeight, dialogHwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)), instance, nullptr);
        SendMessageW(saveButton, WM_SETFONT, reinterpret_cast<WPARAM>(controlFont), TRUE);

        HWND cancelButton = CreateWindowExW(
            0, L"BUTTON", cancelButtonLabel, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            cancelX, buttonY, buttonWidth, buttonHeight, dialogHwnd,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)), instance, nullptr);
        SendMessageW(cancelButton, WM_SETFONT, reinterpret_cast<WPARAM>(controlFont), TRUE);

        ShowWindow(dialogHwnd, SW_SHOWNORMAL);
        bringDialogToForeground(dialogHwnd);
        SetFocus(state.editApiKey);
        SendMessageW(state.editApiKey, EM_SETSEL, 0, -1);

        MSG msg{};
        while (!state.closed && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (!IsDialogMessageW(dialogHwnd, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        if (msg.message == WM_QUIT) {
            PostQuitMessage(static_cast<int>(msg.wParam));
        }

        if (state.uiFont != nullptr) {
            DeleteObject(state.uiFont);
            state.uiFont = nullptr;
        }
    }

    if (state.saved) {
        invalidateMistralClient();
    }

    configDialogOpen = false;
    if (hooksWereInstalled && controller.currentStage() == core::Stage::listening &&
        keyboardHook == nullptr) {
        (void)installStage1Hooks();
    }
    return state.saved;
}

void WindowsDesktopApp::handleToggleListeningRequest() {
    if (controller.currentStage() == core::Stage::idle &&
        core::shouldPromptForConfiguration(core::ConfigPromptTrigger::usageAttempt,
                                           pipelineConfig)) {
        const bool saved = showConfigDialog(ConfigPromptMode::usageAttemptPrompt);
        if (!saved || core::shouldPromptForConfiguration(core::ConfigPromptTrigger::usageAttempt,
                                                         pipelineConfig)) {
            return;
        }
    }
    applyAction(controller.toggleListening());
}

void WindowsDesktopApp::showAboutDialog() {
    if (aboutDialogOpen) {
        return;
    }
    aboutDialogOpen = true;

    const bool hooksWereInstalled = (keyboardHook != nullptr);
    if (hooksWereInstalled) {
        uninstallStage1Hooks();
    }

    const std::wstring mainInstruction = utf8ToWide(
        std::format("{} v{} (commit {})", core::licenseInfo::applicationDisplayName,
                    core::versionInfo::version, core::versionInfo::gitCommit));
    const std::wstring content = utf8ToWide(std::format(
        "{0}\n\n"
        "Mesharet is Free Software by {1}, provided under the GNU General Public License v3.0 or "
        "later ({2}). You are free to use, study, modify, and redistribute it under the terms of "
        "the GNU GPL.\n\n"
        "This program is distributed in the hope that it will be useful, but WITHOUT ANY "
        "WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A "
        "PARTICULAR PURPOSE.\n\n"
        "License: <a href=\"{3}\">{3}</a>\n"
        "Third-party attributions: see {4} (bundled with Mesharet).",
        core::licenseInfo::copyrightLine, core::licenseInfo::vendorName,
        core::licenseInfo::spdxIdentifier, core::licenseInfo::licenseUrl,
        core::licenseInfo::thirdPartyLicensesFile));

    TASKDIALOGCONFIG dialogConfig{};
    dialogConfig.cbSize = sizeof(TASKDIALOGCONFIG);
    dialogConfig.hwndParent = nullptr;
    dialogConfig.hInstance = GetModuleHandleW(nullptr);
    dialogConfig.dwFlags = TDF_ENABLE_HYPERLINKS | TDF_ALLOW_DIALOG_CANCELLATION;
    dialogConfig.dwCommonButtons = TDCBF_OK_BUTTON;
    dialogConfig.pszWindowTitle = L"About Mesharet";
    dialogConfig.pszMainIcon = MAKEINTRESOURCEW(IDI_MESHARET_APP);
    dialogConfig.pszMainInstruction = mainInstruction.c_str();
    dialogConfig.pszContent = content.c_str();
    dialogConfig.pfCallback = &aboutTaskDialogCallback;

    if (FAILED(TaskDialogIndirect(&dialogConfig, nullptr, nullptr, nullptr))) {
        const std::wstring fallbackText = utf8ToWide(core::formatAboutSummary());
        MessageBoxW(nullptr, fallbackText.c_str(), L"About Mesharet", MB_OK | MB_ICONINFORMATION);
    }

    aboutDialogOpen = false;
    if (hooksWereInstalled && controller.currentStage() == core::Stage::listening &&
        keyboardHook == nullptr) {
        (void)installStage1Hooks();
    }
}

bool WindowsDesktopApp::ensureMistralClientReady(std::string& errorMessage) {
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
    if (const auto userCfg = core::loadUserConfig(); userCfg && !userCfg->transcriptionLanguage.empty()) {
        effectiveConfig.transcriptionLanguage = userCfg->transcriptionLanguage;
    }

    mistralClient =
        std::make_shared<core::MistralClient>(*httpClient, *apiKey, std::move(effectiveConfig));
    return true;
}

bool WindowsDesktopApp::startLiveAudioCapture(std::string& errorMessage) {
    if (audioCapture == nullptr) {
        errorMessage = "Audio capture backend is unavailable.";
        return false;
    }
    if (audioCapture->isCapturing()) {
        return true;
    }

    vadBuffer.reset();
    const auto startResult =
        audioCapture->start([this](std::span<const std::int16_t> samples) {
            if (promptAmendment.isRecording()) {
                promptAmendment.pushAudioSamples(samples);
                return;
            }
            const bool becameActive = vadBuffer.pushSamples(samples, GetTickCount64());
            if (becameActive && messageWindow != nullptr) {
                PostMessageW(messageWindow, wmSpeechDetected, 0, 0);
            }
        });
    if (!startResult) {
        errorMessage = startResult.error();
        return false;
    }
    return true;
}

void WindowsDesktopApp::stopLiveAudioCapture() {
    if (audioCapture != nullptr && audioCapture->isCapturing()) {
        audioCapture->stop();
    }
    vadBuffer.reset();
}

void WindowsDesktopApp::startPipelineWorker() {
    {
        std::scoped_lock lock(pipelineMutex);
        pipelineStopping = false;
    }
    pipelineThread = std::thread(&WindowsDesktopApp::pipelineWorkerLoop, this);
}

void WindowsDesktopApp::stopPipelineWorker() {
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

void WindowsDesktopApp::pipelineWorkerLoop() {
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
                        .targetWindowRoot = job.targetWindowRoot,
                        .appendTrailingSpace = job.appendTrailingSpace,
                        .followUpKey = job.followUpKey,
                        .forceClipboardOnly = job.forceClipboardOnly,
                        .result = std::move(processingResult),
                    });
                }
            }
        }

        if (messageWindow != nullptr) {
            PostMessageW(messageWindow, wmPipelineResult, 0, 0);
        }
    }
}

void WindowsDesktopApp::enqueueAudioPipelineJob(bool appendTrailingSpace,
                                                core::FollowUpKey followUpKey,
                                                bool forceClipboardOnly) {
    const std::vector<std::int16_t> samples = vadBuffer.takeUtterance();
    if (samples.empty()) {
        return;
    }

    std::string clientError;
    if (!ensureMistralClientReady(clientError)) {
        updateHud(false, currentHudVisualState(), clientError);
        return;
    }

    std::vector<std::byte> wavBytes = core::encodePcm16ToWav(samples, core::defaultAudioSampleRateHz,
                                                             core::defaultAudioChannels);
    PipelineJob job{
        .generation = activeTargetGeneration,
        .targetWindowRoot = targetWindowRoot,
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

void WindowsDesktopApp::handlePipelineResults() {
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
                if (controller.currentStage() == core::Stage::listening) {
                    updateHud(false, currentHudVisualState(), errText);
                } else {
                    const std::wstring wideErr = utf8ToWide(errText);
                    MessageBoxW(nullptr, wideErr.c_str(), L"Mesharet - Prompt Amendment Error",
                                MB_OK | MB_ICONERROR);
                }
                continue;
            }
            promptAmendment.completeProcessing(*item.promptResult);
            const std::string saved = promptAmendment.currentAmendment();
            if (const auto saveRes = core::savePromptAmendment(saved); !saveRes) {
                const std::string errText = "Prompt save error: " + saveRes.error();
                if (controller.currentStage() == core::Stage::listening) {
                    updateHud(false, currentHudVisualState(), errText);
                }
            } else if (controller.currentStage() == core::Stage::listening) {
                updateHud(false, currentHudVisualState(), "Context prompt saved");
            }
            syncPromptAmendmentToClient();
            continue;
        }

        const std::size_t previousCount =
            inFlightPipelineJobs.fetch_sub(1, std::memory_order_acq_rel);
        if (previousCount == 0) {
            inFlightPipelineJobs.store(0, std::memory_order_release);
        }

        if (!item.result) {
            const std::string errorStatus = "AI error: " + item.result.error();
            if (controller.currentStage() == core::Stage::listening) {
                updateHud(false, currentHudVisualState(), errorStatus);
            } else {
                updateHud(true, core::HudVisualState::clipboardAlert, errorStatus);
                if (messageWindow != nullptr) {
                    SetTimer(messageWindow, timerHideAlertHudId, hideAlertHudDelayMs, nullptr);
                }
            }
            updateTrayTooltip();
            continue;
        }

        std::string finalText = item.result->finalText;
        if (finalText.empty()) {
            if (controller.currentStage() == core::Stage::listening) {
                updateHud(false, currentHudVisualState(), "No speech recognized (listening)");
            }
            updateTrayTooltip();
            continue;
        }

        const HWND currentForegroundRoot = rootWindowOf(GetForegroundWindow());
        const bool routeToClipboard = item.forceClipboardOnly ||
                                      (item.generation < activeTargetGeneration) ||
                                      (controller.currentStage() != core::Stage::listening) ||
                                      (currentForegroundRoot != item.targetWindowRoot);

        if (routeToClipboard) {
            if (messageWindow != nullptr) {
                KillTimer(messageWindow, timerRestoreClipboardId);
            }
            const auto copyResult =
                textInjector.copyTextToClipboardPermanently(messageWindow, finalText);
            const std::string status =
                copyResult ? ("Copied to clipboard (STT " +
                              std::to_string(item.result->transcriptionMs) + " ms)")
                           : copyResult.error();
            if (controller.currentStage() == core::Stage::listening) {
                updateHud(false, currentHudVisualState(), status);
            } else {
                updateHud(true, core::HudVisualState::clipboardAlert, status);
                if (messageWindow != nullptr) {
                    SetTimer(messageWindow, timerHideAlertHudId, hideAlertHudDelayMs, nullptr);
                }
            }
            updateTrayTooltip();
            continue;
        }

        if (item.appendTrailingSpace) {
            finalText.push_back(' ');
        }
        enqueueInjection(std::move(finalText), item.followUpKey);
        updateHud(false, currentHudVisualState(), formatTimingSummary(*item.result));
        updateTrayTooltip();
    }
}

bool WindowsDesktopApp::installStage1Hooks() {
    if (keyboardHook == nullptr) {
        swallowedVirtualKeys.fill(false);
        keyboardHook = SetWindowsHookExW(WH_KEYBOARD_LL, &WindowsDesktopApp::lowLevelKeyboardProc,
                                         GetModuleHandleW(nullptr), 0);
        if (keyboardHook == nullptr) {
            return false;
        }
    }

    if (mouseHook == nullptr) {
        mouseHook = SetWindowsHookExW(WH_MOUSE_LL, &WindowsDesktopApp::lowLevelMouseProc,
                                      GetModuleHandleW(nullptr), 0);
    }

    if (foregroundEventHook == nullptr) {
        foregroundEventHook =
            SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                            &WindowsDesktopApp::foregroundWinEventProc, 0, 0,
                            WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }

    return true;
}

void WindowsDesktopApp::uninstallStage1Hooks() {
    swallowedVirtualKeys.fill(false);

    if (keyboardHook != nullptr) {
        UnhookWindowsHookEx(keyboardHook);
        keyboardHook = nullptr;
    }

    if (mouseHook != nullptr) {
        UnhookWindowsHookEx(mouseHook);
        mouseHook = nullptr;
    }

    if (foregroundEventHook != nullptr) {
        UnhookWinEvent(foregroundEventHook);
        foregroundEventHook = nullptr;
    }
}

bool WindowsDesktopApp::isPipelineBusy() const noexcept {
    return injectionInFlight || !injectionQueue.empty() ||
           inFlightPipelineJobs.load(std::memory_order_acquire) > 0;
}

core::HudVisualState WindowsDesktopApp::currentHudVisualState() const noexcept {
    if (controller.hasSpeech()) {
        return core::HudVisualState::speechReady;
    }
    if (inFlightPipelineJobs.load(std::memory_order_acquire) > 0) {
        return core::HudVisualState::processing;
    }
    return core::HudVisualState::listeningFree;
}

void WindowsDesktopApp::rescueQueuedInjectionsToClipboard() {
    std::string combined;
    for (const auto& pending : injectionQueue) {
        const std::string& fragment =
            pending.remainingText.empty() ? pending.fullText : pending.remainingText;
        if (!fragment.empty()) {
            combined.append(fragment);
        }
    }
    cancelPendingInjections();
    if (!combined.empty() && messageWindow != nullptr) {
        KillTimer(messageWindow, timerRestoreClipboardId);
        (void)textInjector.copyTextToClipboardPermanently(messageWindow, combined);
    }
}

void WindowsDesktopApp::cancelPendingInjections() {
    injectionQueue.clear();
    injectionInFlight = false;
    if (messageWindow != nullptr) {
        KillTimer(messageWindow, timerPasteRemainderId);
        KillTimer(messageWindow, timerFollowUpId);
        KillTimer(messageWindow, timerNextInjectionId);
    }
}

void WindowsDesktopApp::applyAction(const core::InteractionAction& action) {
    if (messageWindow != nullptr) {
        KillTimer(messageWindow, timerHideAlertHudId);
    }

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
        enqueueInjection({}, action.followUpKey);
    }

    if (action.nextStage == core::Stage::listening) {
        if (keyboardHook == nullptr) {
            std::string initError;
            if (!ensureMistralClientReady(initError)) {
                (void)controller.exitListening();
                uninstallStage1Hooks();
                stopLiveAudioCapture();
                miniHud.hide();
                updateTrayTooltip();
                const std::wstring wideError = utf8ToWide(initError);
                MessageBoxW(nullptr, wideError.c_str(), L"mesharet - Configuration Error",
                            MB_OK | MB_ICONERROR);
                return;
            }

            if (!startLiveAudioCapture(initError)) {
                (void)controller.exitListening();
                uninstallStage1Hooks();
                stopLiveAudioCapture();
                miniHud.hide();
                updateTrayTooltip();
                const std::wstring wideError = utf8ToWide(initError);
                MessageBoxW(nullptr, wideError.c_str(), L"mesharet - Microphone Error",
                            MB_OK | MB_ICONERROR);
                return;
            }

            targetWindowRoot = rootWindowOf(GetForegroundWindow());
            ++activeTargetGeneration;
        }

        if (!installStage1Hooks()) {
            (void)controller.exitListening();
            uninstallStage1Hooks();
            stopLiveAudioCapture();
            miniHud.hide();
            updateTrayTooltip();
            MessageBoxW(nullptr, L"Failed to install Windows keyboard hook (WH_KEYBOARD_LL).",
                        L"mesharet", MB_OK | MB_ICONERROR);
            return;
        }

        if (action.hudVisible) {
            updateHud(true, currentHudVisualState(), action.statusMessage);
        }
    } else {
        uninstallStage1Hooks();
        stopLiveAudioCapture();
        targetWindowRoot = nullptr;
        if (action.hudVisible && action.hudTemporaryAlert) {
            updateHud(true, core::HudVisualState::clipboardAlert, action.statusMessage);
            if (messageWindow != nullptr) {
                SetTimer(messageWindow, timerHideAlertHudId, hideAlertHudDelayMs, nullptr);
            }
        } else {
            miniHud.hide();
        }
    }

    updateTrayTooltip();
}

void WindowsDesktopApp::enqueueInjection(std::string textToInsert, core::FollowUpKey followUpKey) {
    injectionQueue.push_back(PendingInjection{
        .fullText = std::move(textToInsert),
        .remainingText = {},
        .followUpKey = followUpKey,
    });
    if (!injectionInFlight) {
        startNextInjection();
    }
}

void WindowsDesktopApp::startNextInjection() {
    if (messageWindow == nullptr || injectionQueue.empty()) {
        injectionInFlight = false;
        return;
    }

    injectionInFlight = true;
    PendingInjection& current = injectionQueue.front();

    if (!current.fullText.empty()) {
        KillTimer(messageWindow, timerRestoreClipboardId);
        const auto firstCharResult = textInjector.sendFirstCharacter(current.fullText);
        if (!firstCharResult) {
            updateHud(false, currentHudVisualState(), firstCharResult.error());
            injectionQueue.pop_front();
            if (!injectionQueue.empty()) {
                SetTimer(messageWindow, timerNextInjectionId, nextInjectionDelayMs, nullptr);
            } else {
                injectionInFlight = false;
            }
            return;
        }

        current.remainingText = *firstCharResult;
        if (!current.remainingText.empty()) {
            // Pause briefly so spreadsheet cell editors (Google Sheets, Calc, Excel) finish
            // initializing after the 1st character before pasting the remaining text.
            SetTimer(messageWindow, timerPasteRemainderId, pasteRemainderDelayMs, nullptr);
        } else {
            // Single-character utterance already typed; proceed straight to follow-up key.
            SetTimer(messageWindow, timerFollowUpId, followUpDelayMs, nullptr);
        }
        return;
    }

    const core::FollowUpKey followUpKey = current.followUpKey;
    injectionQueue.pop_front();
    if (followUpKey != core::FollowUpKey::none) {
        const auto keyResult = textInjector.sendFollowUpKey(followUpKey);
        if (!keyResult) {
            updateHud(false, currentHudVisualState(), keyResult.error());
        }
    }

    if (!injectionQueue.empty()) {
        SetTimer(messageWindow, timerNextInjectionId, nextInjectionDelayMs, nullptr);
    } else {
        injectionInFlight = false;
    }
}

void WindowsDesktopApp::handlePasteRemainderTimer() {
    if (messageWindow == nullptr) {
        return;
    }

    KillTimer(messageWindow, timerPasteRemainderId);

    if (injectionQueue.empty()) {
        injectionInFlight = false;
        return;
    }

    PendingInjection& current = injectionQueue.front();
    if (!current.remainingText.empty()) {
        const auto pasteResult = textInjector.beginPasteText(messageWindow, current.remainingText);
        current.remainingText.clear();
        if (!pasteResult) {
            updateHud(false, currentHudVisualState(), pasteResult.error());
            injectionQueue.pop_front();
            if (!injectionQueue.empty()) {
                SetTimer(messageWindow, timerNextInjectionId, nextInjectionDelayMs, nullptr);
            } else {
                injectionInFlight = false;
            }
            return;
        }
    }

    SetTimer(messageWindow, timerFollowUpId, followUpDelayMs, nullptr);
}

void WindowsDesktopApp::handleFollowUpTimer() {
    if (messageWindow == nullptr) {
        return;
    }

    KillTimer(messageWindow, timerFollowUpId);

    if (!injectionQueue.empty()) {
        const core::FollowUpKey followUpKey = injectionQueue.front().followUpKey;
        injectionQueue.pop_front();

        if (followUpKey != core::FollowUpKey::none) {
            const auto keyResult = textInjector.sendFollowUpKey(followUpKey);
            if (!keyResult) {
                updateHud(false, currentHudVisualState(), keyResult.error());
            }
        }
    }

    if (!injectionQueue.empty()) {
        SetTimer(messageWindow, timerNextInjectionId, nextInjectionDelayMs, nullptr);
    } else {
        injectionInFlight = false;
        if (textInjector.hasPendingClipboardRestore()) {
            SetTimer(messageWindow, timerRestoreClipboardId, restoreClipboardDelayMs, nullptr);
        }
    }
}

void WindowsDesktopApp::handleNextInjectionTimer() {
    if (messageWindow == nullptr) {
        return;
    }

    KillTimer(messageWindow, timerNextInjectionId);
    startNextInjection();
}

void WindowsDesktopApp::handleRestoreClipboardTimer() {
    if (messageWindow == nullptr) {
        return;
    }

    KillTimer(messageWindow, timerRestoreClipboardId);
    if (!injectionInFlight && injectionQueue.empty()) {
        textInjector.restoreClipboardIfUnchanged(messageWindow);
    }
}

void WindowsDesktopApp::handleHideAlertHudTimer() {
    if (messageWindow == nullptr) {
        return;
    }

    KillTimer(messageWindow, timerHideAlertHudId);
    if (controller.currentStage() == core::Stage::idle) {
        miniHud.hide();
    }
}

LRESULT CALLBACK WindowsDesktopApp::windowProc(HWND hwnd, UINT message, WPARAM wParam,
                                               LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* createStruct = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<WindowsDesktopApp*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->messageWindow = hwnd;
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    auto* self = reinterpret_cast<WindowsDesktopApp*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self == nullptr) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    if (self->taskbarCreatedMessage != 0 && message == self->taskbarCreatedMessage) {
        (void)self->addTrayIcon(false);
        self->updateTrayTooltip();
        return 0;
    }

    switch (message) {
        case WM_HOTKEY:
            if (static_cast<int>(wParam) == hotkeyToggleListeningId) {
                self->handleToggleListeningRequest();
            }
            return 0;
        case WM_TIMER:
            if (wParam == timerPasteRemainderId) {
                self->handlePasteRemainderTimer();
            } else if (wParam == timerFollowUpId) {
                self->handleFollowUpTimer();
            } else if (wParam == timerNextInjectionId) {
                self->handleNextInjectionTimer();
            } else if (wParam == timerRestoreClipboardId) {
                self->handleRestoreClipboardTimer();
            } else if (wParam == timerHideAlertHudId) {
                self->handleHideAlertHudTimer();
            }
            return 0;
        case wmTrayCallback:
            switch (LOWORD(lParam)) {
                case WM_LBUTTONUP:
                case WM_LBUTTONDBLCLK: {
                    const std::uint64_t now = GetTickCount64();
                    if (now - self->lastWindowSwitchExitTickMs < trayDebounceAfterAutoExitMs) {
                        return 0;
                    }
                    self->handleToggleListeningRequest();
                    return 0;
                }
                case WM_RBUTTONUP:
                case WM_CONTEXTMENU:
                    self->showTrayContextMenu();
                    return 0;
                default:
                    return 0;
            }
        case wmControlKeyAction: {
            const auto controlKey = static_cast<core::ControlKey>(wParam);
            if (controlKey == core::ControlKey::escape && self->promptAmendment.isRecording()) {
                self->handleUiAction(core::uiActionId::promptAbort);
                return 0;
            }
            self->applyAction(self->controller.handleControlKey(controlKey));
            return 0;
        }
        case wmSpeechDetected:
            if (self->controller.currentStage() == core::Stage::listening &&
                self->vadBuffer.hasSpeech() && !self->controller.hasSpeech()) {
                self->applyAction(self->controller.setHasSpeech(true));
            }
            return 0;
        case wmPipelineResult:
            self->handlePipelineResults();
            return 0;
        case wmSameWindowClick: {
            const auto action = self->controller.handleSameWindowClick(self->isPipelineBusy());
            if (action.consumed) {
                self->applyAction(action);
            }
            return 0;
        }
        case wmWindowSwitchDetected:
            if (self->controller.currentStage() == core::Stage::listening) {
                self->lastWindowSwitchExitTickMs = GetTickCount64();
                self->applyAction(self->controller.handleWindowSwitch(self->isPipelineBusy()));
            }
            return 0;
        case wmUiAction:
            self->drainPendingUiActions();
            return 0;
        case wmStartupConfigCheck:
            if (core::shouldPromptForConfiguration(core::ConfigPromptTrigger::startup,
                                                   self->pipelineConfig)) {
                (void)self->showConfigDialog(ConfigPromptMode::startupPrompt);
            }
            return 0;
        case WM_COMMAND: {
            const UINT cmdId = LOWORD(wParam);
            if (cmdId >= menuActionBaseId) {
                const std::size_t index = static_cast<std::size_t>(cmdId - menuActionBaseId);
                if (index < self->activeTrayMenuActions.size()) {
                    const std::string actionId = self->activeTrayMenuActions[index];
                    self->handleUiAction(actionId);
                }
            }
            return 0;
        }
        case WM_CLOSE:
            PostQuitMessage(0);
            return 0;
        case WM_QUERYENDSESSION:
            return TRUE;
        case WM_ENDSESSION:
            if (wParam != FALSE) {
                PostQuitMessage(0);
            }
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

LRESULT CALLBACK WindowsDesktopApp::lowLevelKeyboardProc(int code, WPARAM wParam, LPARAM lParam) {
    WindowsDesktopApp* self = activeInstance;
    if (code != HC_ACTION || self == nullptr || self->messageWindow == nullptr) {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }

    const auto* keyInfo = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
    if (keyInfo == nullptr) {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }

    // Never re-intercept synthetic keystrokes injected by SendInput (ours or other tools).
    if ((keyInfo->flags & LLKHF_INJECTED) != 0 ||
        keyInfo->dwExtraInfo == static_cast<ULONG_PTR>(mesharetInjectedExtraInfo)) {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }

    const DWORD vk = keyInfo->vkCode;
    if (vk >= self->swallowedVirtualKeys.size()) {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }

    if (wParam == WM_KEYUP || wParam == WM_SYSKEYUP) {
        if (self->swallowedVirtualKeys[vk]) {
            self->swallowedVirtualKeys[vk] = false;
            return 1;
        }
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }

    if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
        if (self->swallowedVirtualKeys[vk]) {
            // Swallow key-repeat events while the user holds an intercepted key down.
            return 1;
        }

        const auto controlKey = mapToControlKey(vk);
        if (controlKey.has_value() && self->controller.shouldSwallowControlKey(*controlKey)) {
            self->swallowedVirtualKeys[vk] = true;
            PostMessageW(self->messageWindow, wmControlKeyAction, static_cast<WPARAM>(*controlKey),
                         0);
            return 1;
        }

        // Briefly gate VAD while the user is actively typing so keyboard clicks do not trigger
        // hasSpeech == true during free typing/navigation.
        if (!isModifierVirtualKey(vk) && !self->controller.hasSpeech()) {
            self->vadBuffer.notifyTypingActivity(GetTickCount64());
        }
    }

    return CallNextHookEx(nullptr, code, wParam, lParam);
}

LRESULT CALLBACK WindowsDesktopApp::lowLevelMouseProc(int code, WPARAM wParam, LPARAM lParam) {
    WindowsDesktopApp* self = activeInstance;
    if (code == HC_ACTION && self != nullptr && self->messageWindow != nullptr &&
        self->controller.currentStage() == core::Stage::listening) {
        // Observe button presses without ever blocking or delaying clicks. Scrolling (WM_MOUSEWHEEL
        // / WM_MOUSEHWHEEL) and mouse movement are intentionally ignored.
        if (wParam == WM_LBUTTONDOWN || wParam == WM_RBUTTONDOWN || wParam == WM_MBUTTONDOWN) {
            const auto* mouseInfo = reinterpret_cast<const MSLLHOOKSTRUCT*>(lParam);
            if (mouseInfo != nullptr &&
                !self->miniHud.containsScreenPoint(mouseInfo->pt.x, mouseInfo->pt.y)) {
                HWND hitWindow = WindowFromPoint(mouseInfo->pt);
                HWND hitRoot = rootWindowOf(hitWindow);
                if (hitRoot != nullptr && hitRoot == self->targetWindowRoot) {
                    PostMessageW(self->messageWindow, wmSameWindowClick, 0, 0);
                }
            }
        }
    }

    return CallNextHookEx(nullptr, code, wParam, lParam);
}

void CALLBACK WindowsDesktopApp::foregroundWinEventProc(HWINEVENTHOOK /*hook*/, DWORD event,
                                                        HWND hwnd, LONG /*objectId*/,
                                                        LONG /*childId*/, DWORD /*eventThread*/,
                                                        DWORD /*eventTime*/) {
    WindowsDesktopApp* self = activeInstance;
    if (event != EVENT_SYSTEM_FOREGROUND || self == nullptr || self->messageWindow == nullptr ||
        self->controller.currentStage() != core::Stage::listening || hwnd == nullptr) {
        return;
    }

    HWND newRoot = rootWindowOf(hwnd);
    if (newRoot == nullptr || newRoot == self->targetWindowRoot || newRoot == self->messageWindow ||
        newRoot == self->miniHud.handle()) {
        return;
    }

    PostMessageW(self->messageWindow, wmWindowSwitchDetected, 0, 0);
}

std::unique_ptr<IDesktopApp> createDesktopApp(core::InteractionConfig config) {
    return std::make_unique<WindowsDesktopApp>(std::move(config));
}

} // namespace mesharet::platform
