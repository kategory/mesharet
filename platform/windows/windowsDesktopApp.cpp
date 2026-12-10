#include "platform/windows/windowsDesktopApp.hpp"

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

#include <shellapi.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace mesharet::platform {

namespace {

constexpr wchar_t hiddenWindowClassName[] = L"KategoryMesharetHiddenWindow";
constexpr wchar_t singleInstanceMutexName[] = L"Local\\Kategory.mesharet.SingleInstance";

constexpr UINT trayIconId = 1;
constexpr int hotkeyToggleListeningId = 1;

constexpr UINT wmTrayCallback = WM_APP + 1;
constexpr UINT wmControlKeyAction = WM_APP + 2;
constexpr UINT wmHudCycleMode = WM_APP + 3;
constexpr UINT wmHudStopListening = WM_APP + 4;
constexpr UINT wmSimulateSpeech = WM_APP + 5;
constexpr UINT wmSameWindowClick = WM_APP + 6;
constexpr UINT wmWindowSwitchDetected = WM_APP + 7;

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

constexpr UINT menuToggleListeningId = 1001;
constexpr UINT menuSimulateSpeechId = 1002;
constexpr UINT menuModeRawId = 1003;
constexpr UINT menuModeCommandLineId = 1004;
constexpr UINT menuExitId = 1005;

[[nodiscard]] bool isKeyDown(int virtualKey) {
    return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

void suppressAltMenuActivationIfNeeded() {
    if (!isKeyDown(VK_LMENU)) {
        return;
    }

    // Standard unassigned VK mask (0xE8) so releasing Left Alt after Left Alt+S does not activate
    // the foreground window's menu bar (SC_KEYMENU).
    constexpr WORD unassignedMaskVk = 0xE8;
    INPUT inputs[2]{};
    inputs[0].type = INPUT_KEYBOARD;
    inputs[0].ki.wVk = unassignedMaskVk;
    inputs[0].ki.dwExtraInfo = static_cast<ULONG_PTR>(mesharetInjectedExtraInfo);

    inputs[1] = inputs[0];
    inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, inputs, static_cast<int>(sizeof(INPUT)));
}

[[nodiscard]] bool isSimulateSpeechHotkey(DWORD virtualKey) {
    const bool ctrlDown = isKeyDown(VK_CONTROL);
    const bool winDown = isKeyDown(VK_LWIN) || isKeyDown(VK_RWIN);
    const bool leftAltDown = isKeyDown(VK_LMENU);
    const bool rightAltDown = isKeyDown(VK_RMENU);
    const bool shiftDown = isKeyDown(VK_SHIFT);

    if (ctrlDown || winDown || rightAltDown || shiftDown) {
        return false;
    }

    // Prototype speech trigger: Left Alt + S (strictly Left Alt to avoid AltGr collisions) or F9.
    if (virtualKey == 'S' && leftAltDown) {
        return true;
    }
    return virtualKey == VK_F9 && !leftAltDown;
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

[[nodiscard]] HWND rootWindowOf(HWND hwnd) {
    if (hwnd == nullptr) {
        return nullptr;
    }
    HWND root = GetAncestor(hwnd, GA_ROOT);
    return (root != nullptr) ? root : hwnd;
}

[[nodiscard]] HudVisualState visualStateForController(const core::InteractionController& ctrl) {
    return ctrl.hasSpeech() ? HudVisualState::speechReady : HudVisualState::listeningFree;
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

} // namespace

WindowsDesktopApp* WindowsDesktopApp::activeInstance = nullptr;

WindowsDesktopApp::WindowsDesktopApp(core::InteractionConfig config)
    : controller(std::move(config)) {}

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

    const auto hudResult = miniHud.create(
        [this]() {
            if (messageWindow != nullptr) {
                PostMessageW(messageWindow, wmSimulateSpeech, 0, 0);
            }
        },
        [this]() {
            if (messageWindow != nullptr) {
                PostMessageW(messageWindow, wmHudCycleMode, 0, 0);
            }
        },
        [this]() {
            if (messageWindow != nullptr) {
                PostMessageW(messageWindow, wmHudStopListening, 0, 0);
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

    activeInstance = this;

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
            L"Press Ctrl+Shift+H to listen. Use Left Alt+S, F9, or [+ Speech] to simulate speech.");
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
        tooltip = controller.hasSpeech()
                      ? L"mesharet - Speech Ready (Space/Enter/Tab/Arrows or Esc)"
                      : L"mesharet - Listening (free typing; Alt+S or F9 to simulate speech)";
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

    const bool isListening = (controller.currentStage() == core::Stage::listening);
    AppendMenuW(menu, MF_STRING, menuToggleListeningId,
                isListening ? L"Stop Listening (Esc / Ctrl+Shift+H)"
                            : L"Start Listening (Ctrl+Shift+H)");
    if (isListening) {
        AppendMenuW(menu, MF_STRING, menuSimulateSpeechId, L"Simulate Speech (Left Alt+S / F9)");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);

    const bool isRawMode = (controller.currentMode() == core::DictationMode::rawTranscript);
    const bool isCliMode = (controller.currentMode() == core::DictationMode::commandLine);
    AppendMenuW(menu, MF_STRING | (isRawMode ? MF_CHECKED : MF_UNCHECKED), menuModeRawId,
                L"Mode: Raw Transcript (Enter passes through)");
    AppendMenuW(menu, MF_STRING | (isCliMode ? MF_CHECKED : MF_UNCHECKED), menuModeCommandLineId,
                L"Mode: Command Line (Enter inserts only)");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, menuExitId, L"Exit mesharet");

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
    return injectionInFlight || !injectionQueue.empty();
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

    if (action.cancelPendingPipeline) {
        cancelPendingInjections();
    }

    std::string statusToDisplay = action.statusMessage;

    if (!action.textToCopyToClipboard.empty()) {
        if (messageWindow != nullptr) {
            KillTimer(messageWindow, timerRestoreClipboardId);
        }
        const auto copyResult = textInjector.copyTextToClipboardPermanently(
            messageWindow, action.textToCopyToClipboard);
        if (!copyResult) {
            statusToDisplay = copyResult.error();
        }
    }

    if (!action.textToInsert.empty() || action.followUpKey != core::FollowUpKey::none) {
        enqueueInjection(action.textToInsert, action.followUpKey);
    }

    const std::string_view modeShort = core::dictationModeShortLabel(controller.currentMode());
    if (action.nextStage == core::Stage::listening) {
        if (keyboardHook == nullptr) {
            targetWindowRoot = rootWindowOf(GetForegroundWindow());
        }
        if (!installStage1Hooks()) {
            const auto fallbackAction = controller.exitListening();
            uninstallStage1Hooks();
            miniHud.hide();
            updateTrayTooltip();
            MessageBoxW(nullptr, L"Failed to install Windows keyboard hook (WH_KEYBOARD_LL).",
                        L"mesharet", MB_OK | MB_ICONERROR);
            (void)fallbackAction;
            return;
        }
        if (action.hudVisible) {
            miniHud.show(visualStateForController(controller), modeShort, statusToDisplay);
        }
    } else {
        uninstallStage1Hooks();
        targetWindowRoot = nullptr;
        if (action.hudVisible && action.hudTemporaryAlert) {
            miniHud.show(HudVisualState::clipboardAlert, modeShort, statusToDisplay);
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
            miniHud.update(visualStateForController(controller),
                           core::dictationModeShortLabel(controller.currentMode()),
                           firstCharResult.error());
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
            miniHud.update(visualStateForController(controller),
                           core::dictationModeShortLabel(controller.currentMode()),
                           keyResult.error());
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
            miniHud.update(visualStateForController(controller),
                           core::dictationModeShortLabel(controller.currentMode()),
                           pasteResult.error());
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
                miniHud.update(visualStateForController(controller),
                               core::dictationModeShortLabel(controller.currentMode()),
                               keyResult.error());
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
                self->applyAction(self->controller.toggleListening());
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
                    self->applyAction(self->controller.toggleListening());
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
            self->applyAction(self->controller.handleControlKey(controlKey));
            return 0;
        }
        case wmSimulateSpeech:
            suppressAltMenuActivationIfNeeded();
            self->applyAction(self->controller.simulateSpeech());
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
        case wmHudCycleMode:
            self->applyAction(self->controller.cycleMode());
            return 0;
        case wmHudStopListening:
            self->applyAction(self->controller.exitListening());
            return 0;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case menuToggleListeningId:
                    self->applyAction(self->controller.toggleListening());
                    return 0;
                case menuSimulateSpeechId:
                    self->applyAction(self->controller.simulateSpeech());
                    return 0;
                case menuModeRawId:
                    self->applyAction(self->controller.setMode(core::DictationMode::rawTranscript));
                    return 0;
                case menuModeCommandLineId:
                    self->applyAction(self->controller.setMode(core::DictationMode::commandLine));
                    return 0;
                case menuExitId:
                    PostQuitMessage(0);
                    return 0;
                default:
                    return 0;
            }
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

        if (isSimulateSpeechHotkey(vk)) {
            self->swallowedVirtualKeys[vk] = true;
            PostMessageW(self->messageWindow, wmSimulateSpeech, 0, 0);
            return 1;
        }

        const auto controlKey = mapToControlKey(vk);
        if (controlKey.has_value() && self->controller.shouldSwallowControlKey(*controlKey)) {
            self->swallowedVirtualKeys[vk] = true;
            PostMessageW(self->messageWindow, wmControlKeyAction, static_cast<WPARAM>(*controlKey),
                         0);
            return 1;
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
