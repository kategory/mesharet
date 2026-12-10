#pragma once

#include "core/interactionModel.hpp"
#include "platform/desktopApp.hpp"
#include "platform/windows/windowsMiniHud.hpp"
#include "platform/windows/windowsTextInjector.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <expected>
#include <string>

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

    core::InteractionController controller;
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
    std::uint64_t lastWindowSwitchExitTickMs{0};
    std::array<bool, 256> swallowedVirtualKeys{};
    std::deque<PendingInjection> injectionQueue;
    bool injectionInFlight{false};

    void cleanup();
    [[nodiscard]] bool addTrayIcon(bool showStartupBalloon);
    void updateTrayTooltip();
    void removeTrayIcon();
    void showTrayContextMenu();

    [[nodiscard]] bool installStage1Hooks();
    void uninstallStage1Hooks();
    [[nodiscard]] bool isPipelineBusy() const noexcept;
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
