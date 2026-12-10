#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <string>
#include <string_view>

struct HWND__;

namespace mesharet::platform {

enum class HudVisualState : std::uint8_t {
    speechReady,
    listeningFree,
    clipboardAlert,
};

class WindowsMiniHud {
public:
    WindowsMiniHud() = default;
    ~WindowsMiniHud();

    WindowsMiniHud(const WindowsMiniHud&) = delete;
    WindowsMiniHud& operator=(const WindowsMiniHud&) = delete;
    WindowsMiniHud(WindowsMiniHud&&) = delete;
    WindowsMiniHud& operator=(WindowsMiniHud&&) = delete;

    [[nodiscard]] std::expected<void, std::string>
    create(std::function<void()> onSimulateSpeechCallback,
           std::function<void()> onCycleModeCallback, std::function<void()> onStopCallback);
    void destroy();

    void show(HudVisualState state, std::string_view modeBadge, std::string_view statusText);
    void update(HudVisualState state, std::string_view modeBadge, std::string_view statusText);
    void hide();

    [[nodiscard]] HWND__* handle() const noexcept;
    [[nodiscard]] bool containsScreenPoint(long screenX, long screenY) const;

private:
    HWND__* windowHandle{nullptr};
    HudVisualState visualState{HudVisualState::speechReady};
    std::wstring modeBadgeText{L"R - Raw"};
    std::wstring statusLineText{L"Speech ready"};
    std::function<void()> onSimulateSpeech;
    std::function<void()> onCycleMode;
    std::function<void()> onStop;

    struct HitRect {
        long left{0};
        long top{0};
        long right{0};
        long bottom{0};
    };

    HitRect speechButtonRect{};
    HitRect modeButtonRect{};
    HitRect stopButtonRect{};

    bool hasCustomPosition{false};
    int customPosX{0};
    int customPosY{0};
    bool dragging{false};
    long dragStartCursorX{0};
    long dragStartCursorY{0};
    long dragStartWindowLeft{0};
    long dragStartWindowTop{0};

    void positionOnForegroundMonitor();
    void paint();
    void handleLeftButtonDown(int x, int y);
    void handleMouseMove();
    void handleLeftButtonUp(int x, int y);
    void cancelDrag();
    [[nodiscard]] bool isOverClickablePill(int x, int y) const noexcept;

    static long long __stdcall windowProc(HWND__* hwnd, unsigned int message,
                                          unsigned long long wParam, long long lParam);
};

} // namespace mesharet::platform
