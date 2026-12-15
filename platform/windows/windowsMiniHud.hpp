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
    processing,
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
    create(std::function<void()> onCycleModeCallback, std::function<void()> onStopCallback,
           std::function<void()> onShowAboutCallback = {});
    void destroy();

    void show(HudVisualState state, std::string_view modeBadge, std::string_view statusText);
    void update(HudVisualState state, std::string_view modeBadge, std::string_view statusText);
    void hide();

    [[nodiscard]] HWND__* handle() const noexcept;
    [[nodiscard]] bool containsScreenPoint(long screenX, long screenY) const;

private:
    HWND__* windowHandle{nullptr};
    HudVisualState visualState{HudVisualState::listeningFree};
    std::wstring modeBadgeText{L"P - Proofread"};
    std::wstring statusLineText{L"Listening"};
    std::function<void()> onCycleMode;
    std::function<void()> onStop;
    std::function<void()> onShowAbout;

    struct HitRect {
        long left{0};
        long top{0};
        long right{0};
        long bottom{0};
    };

    HitRect modeButtonRect{};
    HitRect aboutButtonRect{};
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
