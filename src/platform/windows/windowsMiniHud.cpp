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

#include "platform/windows/windowsMiniHud.hpp"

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
#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <string>

namespace mesharet::platform {

namespace {

constexpr wchar_t hudWindowClassName[] = L"KategoryMesharetMiniHud";

// Kategory CI color palette (AGENTS.md Section 5.2)
constexpr COLORREF colorDarkGray = RGB(87, 86, 86);        // #575656
constexpr COLORREF colorInactiveMode = RGB(118, 117, 117); // subtle inactive mode pill
constexpr COLORREF colorHoverMode = RGB(140, 139, 139);    // hovered inactive mode pill
constexpr COLORREF colorGray80 = RGB(221, 221, 221);       // #DDDDDD
constexpr COLORREF colorGray60 = RGB(188, 187, 187);       // #BCBBBB
constexpr COLORREF colorGray40 = RGB(154, 153, 153);       // #9A9999
constexpr COLORREF colorRed = RGB(227, 6, 19);             // #E30613
constexpr COLORREF colorGreen = RGB(0, 234, 0);            // #00EA00
constexpr COLORREF colorOrange = RGB(255, 126, 0);         // #FF7E00
constexpr COLORREF colorDarkBlue = RGB(25, 118, 225);      // #1976E1
constexpr COLORREF colorWhite = RGB(255, 255, 255);        // #FFFFFF
constexpr COLORREF colorBlack = RGB(0, 0, 0);              // #000000

constexpr int baseHudWidth = 540;
constexpr int baseHudHeight = 70;
constexpr int baseBottomMargin = 28;

constexpr UINT_PTR tooltipBaseModeId = 1;
constexpr UINT_PTR tooltipAboutId = 5;
constexpr UINT_PTR tooltipStopId = 6;

[[nodiscard]] std::wstring utf8ToWide(std::string_view input) {
    if (input.empty()) {
        return {};
    }

    const int requiredSize =
        MultiByteToWideChar(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), nullptr, 0);
    if (requiredSize <= 0) {
        return {};
    }

    std::wstring result(static_cast<std::size_t>(requiredSize), L'\0');
    const int written = MultiByteToWideChar(
        CP_UTF8, 0, input.data(), static_cast<int>(input.size()), result.data(), requiredSize);
    if (written <= 0) {
        return {};
    }
    return result;
}

[[nodiscard]] int scaleDpi(int logicalPixels, UINT dpi) {
    return MulDiv(logicalPixels, static_cast<int>(dpi), 96);
}

[[nodiscard]] bool pointInHitRect(int x, int y, long left, long top, long right, long bottom) {
    return x >= left && x < right && y >= top && y < bottom;
}

void drawRoundedPill(HDC dc, const RECT& rect, int radius, COLORREF fillColor) {
    HBRUSH brush = CreateSolidBrush(fillColor);
    HPEN pen = CreatePen(PS_SOLID, 1, fillColor);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius, radius);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

} // namespace

WindowsMiniHud::~WindowsMiniHud() {
    destroy();
}

std::expected<void, std::string>
WindowsMiniHud::create(std::function<void(core::DictationMode)> onSelectModeCallback,
                       std::function<void()> onStopCallback,
                       std::function<void()> onShowAboutCallback) {
    onSelectMode = std::move(onSelectModeCallback);
    onStop = std::move(onStopCallback);
    onShowAbout = std::move(onShowAboutCallback);

    HINSTANCE instance = GetModuleHandleW(nullptr);

    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(WNDCLASSEXW);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = &WindowsMiniHud::windowProc;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.lpszClassName = hudWindowClassName;

    if (RegisterClassExW(&windowClass) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return std::unexpected(std::string{"Failed to register Mini-HUD window class."});
    }

    constexpr DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    constexpr DWORD style = WS_POPUP;

    windowHandle = CreateWindowExW(exStyle, hudWindowClassName, L"mesharet HUD", style, 0, 0,
                                   baseHudWidth, baseHudHeight, nullptr, nullptr, instance, this);
    if (windowHandle == nullptr) {
        return std::unexpected(std::string{"Failed to create Mini-HUD window."});
    }

    // Request native rounded corners on Windows 11 (safely ignored on older Windows versions).
    const DWM_WINDOW_CORNER_PREFERENCE cornerPreference = DWMWCP_ROUND;
    DwmSetWindowAttribute(windowHandle, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPreference,
                          sizeof(cornerPreference));

    initializeTooltips();
    return {};
}

void WindowsMiniHud::initializeTooltips() {
    if (windowHandle == nullptr) {
        return;
    }

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_WIN95_CLASSES;
    InitCommonControlsEx(&icc);

    tooltipHandle = CreateWindowExW(WS_EX_TOPMOST | WS_EX_NOACTIVATE, TOOLTIPS_CLASSW, nullptr,
                                    WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP, CW_USEDEFAULT,
                                    CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, windowHandle,
                                    nullptr, GetModuleHandleW(nullptr), nullptr);
    if (tooltipHandle == nullptr) {
        return;
    }

    SetWindowPos(tooltipHandle, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SendMessageW(tooltipHandle, TTM_SETDELAYTIME, TTDT_INITIAL, 300);
    SendMessageW(tooltipHandle, TTM_SETMAXTIPWIDTH, 0, 320);

    auto addTool = [this](UINT_PTR toolId, std::string_view textUtf8) {
        std::wstring wideText = utf8ToWide(textUtf8);
        TTTOOLINFOW toolInfo{};
        toolInfo.cbSize = sizeof(TTTOOLINFOW);
        toolInfo.uFlags = TTF_SUBCLASS;
        toolInfo.hwnd = windowHandle;
        toolInfo.uId = toolId;
        toolInfo.lpszText = wideText.data();
        toolInfo.rect = RECT{0, 0, 0, 0};
        SendMessageW(tooltipHandle, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&toolInfo));
    };

    for (std::size_t index = 0; index < modeButtons.size(); ++index) {
        addTool(tooltipBaseModeId + index, core::dictationModeTooltip(modeButtons[index].mode));
    }
    addTool(tooltipAboutId, "About Mesharet");
    addTool(tooltipStopId, "Stop listening (Esc)");
}

void WindowsMiniHud::updateTooltipRects() {
    if (tooltipHandle == nullptr || windowHandle == nullptr) {
        return;
    }

    auto setToolRect = [this](UINT_PTR toolId, const HitRect& hitRect) {
        TTTOOLINFOW toolInfo{};
        toolInfo.cbSize = sizeof(TTTOOLINFOW);
        toolInfo.hwnd = windowHandle;
        toolInfo.uId = toolId;
        toolInfo.rect = RECT{hitRect.left, hitRect.top, hitRect.right, hitRect.bottom};
        SendMessageW(tooltipHandle, TTM_NEWTOOLRECTW, 0, reinterpret_cast<LPARAM>(&toolInfo));
    };

    for (std::size_t index = 0; index < modeButtons.size(); ++index) {
        setToolRect(tooltipBaseModeId + index, modeButtons[index].rect);
    }
    setToolRect(tooltipAboutId, aboutButtonRect);
    setToolRect(tooltipStopId, stopButtonRect);
}

void WindowsMiniHud::destroy() {
    cancelDrag();
    if (tooltipHandle != nullptr) {
        DestroyWindow(tooltipHandle);
        tooltipHandle = nullptr;
    }
    if (windowHandle != nullptr) {
        DestroyWindow(windowHandle);
        windowHandle = nullptr;
    }
}

void WindowsMiniHud::show(HudVisualState state, core::DictationMode activeMode,
                          std::string_view statusText) {
    visualState = state;
    currentMode = activeMode;
    statusLineText = utf8ToWide(statusText);

    if (windowHandle == nullptr) {
        return;
    }

    positionOnForegroundMonitor();
    InvalidateRect(windowHandle, nullptr, FALSE);
    UpdateWindow(windowHandle);
}

void WindowsMiniHud::update(HudVisualState state, core::DictationMode activeMode,
                            std::string_view statusText) {
    visualState = state;
    currentMode = activeMode;
    statusLineText = utf8ToWide(statusText);

    if (windowHandle == nullptr) {
        return;
    }

    InvalidateRect(windowHandle, nullptr, FALSE);
}

void WindowsMiniHud::hide() {
    cancelDrag();
    hoveredMode.reset();
    mouseTracking = false;
    if (windowHandle != nullptr) {
        ShowWindow(windowHandle, SW_HIDE);
    }
}

HWND__* WindowsMiniHud::handle() const noexcept {
    return windowHandle;
}

bool WindowsMiniHud::containsScreenPoint(long screenX, long screenY) const {
    if (windowHandle == nullptr || IsWindowVisible(windowHandle) == FALSE) {
        return false;
    }

    RECT windowRect{};
    if (GetWindowRect(windowHandle, &windowRect) == FALSE) {
        return false;
    }

    const POINT point{screenX, screenY};
    return PtInRect(&windowRect, point) != FALSE;
}

void WindowsMiniHud::positionOnForegroundMonitor() {
    if (windowHandle == nullptr) {
        return;
    }

    HWND foregroundWindow = GetForegroundWindow();
    HMONITOR monitor = MonitorFromWindow(foregroundWindow, MONITOR_DEFAULTTONEAREST);

    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(MONITORINFO);
    RECT workArea{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (monitor != nullptr && GetMonitorInfoW(monitor, &monitorInfo) != 0) {
        workArea = monitorInfo.rcWork;
    }

    const UINT dpi = GetDpiForWindow(windowHandle);
    const int width = scaleDpi(baseHudWidth, dpi);
    const int height = scaleDpi(baseHudHeight, dpi);
    const int margin = scaleDpi(baseBottomMargin, dpi);

    int x = workArea.left + ((workArea.right - workArea.left - width) / 2);
    int y = std::max(workArea.top + margin, workArea.bottom - height - margin);

    if (hasCustomPosition) {
        const POINT savedPoint{customPosX, customPosY};
        HMONITOR savedMonitor = MonitorFromPoint(savedPoint, MONITOR_DEFAULTTONEAREST);
        MONITORINFO savedMonitorInfo{};
        savedMonitorInfo.cbSize = sizeof(MONITORINFO);
        RECT savedWorkArea = workArea;
        if (savedMonitor != nullptr && GetMonitorInfoW(savedMonitor, &savedMonitorInfo) != 0) {
            savedWorkArea = savedMonitorInfo.rcWork;
        }

        const int maxX = std::max<int>(savedWorkArea.left, savedWorkArea.right - width);
        const int maxY = std::max<int>(savedWorkArea.top, savedWorkArea.bottom - height);
        x = std::clamp(customPosX, static_cast<int>(savedWorkArea.left), maxX);
        y = std::clamp(customPosY, static_cast<int>(savedWorkArea.top), maxY);
    }

    SetWindowPos(windowHandle, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void WindowsMiniHud::paint() {
    PAINTSTRUCT paintStruct{};
    HDC screenDc = BeginPaint(windowHandle, &paintStruct);
    if (screenDc == nullptr) {
        return;
    }

    RECT clientRect{};
    GetClientRect(windowHandle, &clientRect);
    const int width = clientRect.right - clientRect.left;
    const int height = clientRect.bottom - clientRect.top;

    HDC memDc = CreateCompatibleDC(screenDc);
    HBITMAP bufferBitmap = CreateCompatibleBitmap(screenDc, width, height);
    HGDIOBJ oldBitmap = SelectObject(memDc, bufferBitmap);

    const UINT dpi = GetDpiForWindow(windowHandle);
    const int padX = scaleDpi(14, dpi);
    const int padY = scaleDpi(10, dpi);
    const int dotSize = scaleDpi(10, dpi);
    const int pillRadius = scaleDpi(8, dpi);

    HBRUSH bgBrush = CreateSolidBrush(colorDarkGray);
    FillRect(memDc, &clientRect, bgBrush);
    DeleteObject(bgBrush);

    COLORREF borderColor = colorGray40;
    if (visualState == HudVisualState::clipboardAlert) {
        borderColor = colorOrange;
    } else if (visualState == HudVisualState::processing) {
        borderColor = colorDarkBlue;
    }
    HBRUSH borderBrush = CreateSolidBrush(borderColor);
    FrameRect(memDc, &clientRect, borderBrush);
    DeleteObject(borderBrush);

    HFONT titleFont = CreateFontW(-scaleDpi(13, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HFONT badgeFont = CreateFontW(-scaleDpi(12, dpi), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    HFONT statusFont = CreateFontW(-scaleDpi(12, dpi), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                   DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                   CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    SetBkMode(memDc, TRANSPARENT);

    const int topRowHeight = scaleDpi(24, dpi);
    const int dotY = padY + ((topRowHeight - dotSize) / 2);

    COLORREF dotColor = colorGreen;
    const wchar_t* titleText = L"mesharet \u00B7 LISTENING";
    if (visualState == HudVisualState::speechReady) {
        dotColor = colorRed;
        titleText = L"mesharet \u00B7 SPEECH READY";
    } else if (visualState == HudVisualState::processing) {
        dotColor = colorDarkBlue;
        titleText = L"mesharet \u00B7 PROCESSING";
    } else if (visualState == HudVisualState::clipboardAlert) {
        dotColor = colorOrange;
        titleText = L"mesharet \u00B7 COPIED";
    }

    HBRUSH dotBrush = CreateSolidBrush(dotColor);
    HPEN dotPen = CreatePen(PS_SOLID, 1, dotColor);
    HGDIOBJ oldBrush = SelectObject(memDc, dotBrush);
    HGDIOBJ oldPen = SelectObject(memDc, dotPen);
    Ellipse(memDc, padX, dotY, padX + dotSize, dotY + dotSize);
    SelectObject(memDc, oldPen);
    SelectObject(memDc, oldBrush);
    DeleteObject(dotPen);
    DeleteObject(dotBrush);

    for (auto& button : modeButtons) {
        button.rect = {};
    }
    aboutButtonRect = {};
    stopButtonRect = {};

    const int pillHeight = scaleDpi(22, dpi);
    const int pillTop = padY + ((topRowHeight - pillHeight) / 2);
    const int gap = scaleDpi(6, dpi);
    const int modeGap = scaleDpi(4, dpi);
    int rightEdge = width - padX;

    HGDIOBJ oldFont = SelectObject(memDc, badgeFont);

    if (visualState != HudVisualState::clipboardAlert) {
        // [Esc] stop pill
        const int stopWidth = scaleDpi(42, dpi);
        RECT stopRect{rightEdge - stopWidth, pillTop, rightEdge, pillTop + pillHeight};
        stopButtonRect = {stopRect.left, stopRect.top, stopRect.right, stopRect.bottom};
        drawRoundedPill(memDc, stopRect, pillRadius, colorGray60);
        SetTextColor(memDc, colorBlack);
        DrawTextW(memDc, L"Esc", -1, &stopRect,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        rightEdge = stopRect.left - gap;

        // [i] About pill (clickable)
        const int aboutWidth = scaleDpi(24, dpi);
        RECT aboutRect{rightEdge - aboutWidth, pillTop, rightEdge, pillTop + pillHeight};
        aboutButtonRect = {aboutRect.left, aboutRect.top, aboutRect.right, aboutRect.bottom};
        drawRoundedPill(memDc, aboutRect, pillRadius, colorGray40);
        SetTextColor(memDc, colorWhite);
        DrawTextW(memDc, L"i", -1, &aboutRect,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        rightEdge = aboutRect.left - gap;

        // Compact single-letter mode buttons: [V] [C] [E] [T] (laid out left-to-right).
        const int modeButtonWidth = scaleDpi(26, dpi);
        const int totalModesWidth =
            static_cast<int>(modeButtons.size()) * modeButtonWidth +
            static_cast<int>(modeButtons.size() - 1U) * modeGap;
        int modeLeft = rightEdge - totalModesWidth;
        for (auto& button : modeButtons) {
            RECT btnRect{modeLeft, pillTop, modeLeft + modeButtonWidth, pillTop + pillHeight};
            button.rect = {btnRect.left, btnRect.top, btnRect.right, btnRect.bottom};

            const bool isActive = (button.mode == currentMode);
            const bool isHovered = (!isActive && hoveredMode == button.mode);
            const COLORREF fillColor =
                isActive ? colorDarkBlue : (isHovered ? colorHoverMode : colorInactiveMode);
            const COLORREF textColor = isActive ? colorWhite : colorGray80;

            drawRoundedPill(memDc, btnRect, pillRadius, fillColor);
            SetTextColor(memDc, textColor);
            const std::wstring keyWide = utf8ToWide(core::dictationModeKey(button.mode));
            DrawTextW(memDc, keyWide.c_str(), -1, &btnRect,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            modeLeft = btnRect.right + modeGap;
        }
        rightEdge = (rightEdge - totalModesWidth) - gap;

        // Persistent Speech Buffer Indicator pill (non-clickable live status):
        // Kategory Orange when speech is buffered, Dark Blue when AI is processing, Gray when empty.
        const int speechWidth = scaleDpi(68, dpi);
        RECT speechRect{rightEdge - speechWidth, pillTop, rightEdge, pillTop + pillHeight};
        COLORREF speechBg = colorGray40;
        COLORREF speechFg = colorWhite;
        const wchar_t* speechLabel = L"Mic";
        if (visualState == HudVisualState::speechReady) {
            speechBg = colorOrange;
            speechFg = colorBlack;
            speechLabel = L"Speech";
        } else if (visualState == HudVisualState::processing) {
            speechBg = colorDarkBlue;
            speechFg = colorWhite;
            speechLabel = L"AI...";
        }
        drawRoundedPill(memDc, speechRect, pillRadius, speechBg);
        SetTextColor(memDc, speechFg);
        DrawTextW(memDc, speechLabel, -1, &speechRect,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        rightEdge = speechRect.left - gap;
    }

    updateTooltipRects();

    SelectObject(memDc, titleFont);
    SetTextColor(memDc, colorWhite);
    RECT titleRect{padX + dotSize + scaleDpi(8, dpi), padY, rightEdge, padY + topRowHeight};
    DrawTextW(memDc, titleText, -1, &titleRect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    SelectObject(memDc, statusFont);
    SetTextColor(memDc, colorGray80);
    RECT statusRect{padX, padY + topRowHeight + scaleDpi(4, dpi), width - padX, height - padY};
    DrawTextW(memDc, statusLineText.c_str(), -1, &statusRect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    SelectObject(memDc, oldFont);
    DeleteObject(titleFont);
    DeleteObject(badgeFont);
    DeleteObject(statusFont);

    BitBlt(screenDc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);

    SelectObject(memDc, oldBitmap);
    DeleteObject(bufferBitmap);
    DeleteDC(memDc);

    EndPaint(windowHandle, &paintStruct);
}

std::optional<core::DictationMode> WindowsMiniHud::hitTestModeButton(int x, int y) const noexcept {
    for (const auto& button : modeButtons) {
        if (pointInHitRect(x, y, button.rect.left, button.rect.top, button.rect.right,
                           button.rect.bottom)) {
            return button.mode;
        }
    }
    return std::nullopt;
}

bool WindowsMiniHud::isOverClickablePill(int x, int y) const noexcept {
    return hitTestModeButton(x, y).has_value() ||
           pointInHitRect(x, y, aboutButtonRect.left, aboutButtonRect.top, aboutButtonRect.right,
                          aboutButtonRect.bottom) ||
           pointInHitRect(x, y, stopButtonRect.left, stopButtonRect.top, stopButtonRect.right,
                          stopButtonRect.bottom);
}

void WindowsMiniHud::handleLeftButtonDown(int x, int y) {
    if (windowHandle == nullptr || isOverClickablePill(x, y)) {
        return;
    }

    POINT cursorPos{};
    RECT windowRect{};
    if (GetCursorPos(&cursorPos) == FALSE || GetWindowRect(windowHandle, &windowRect) == FALSE) {
        return;
    }

    dragging = true;
    dragStartCursorX = cursorPos.x;
    dragStartCursorY = cursorPos.y;
    dragStartWindowLeft = windowRect.left;
    dragStartWindowTop = windowRect.top;
    SetCapture(windowHandle);
}

void WindowsMiniHud::handleMouseMove(int x, int y) {
    if (windowHandle == nullptr) {
        return;
    }

    if (dragging) {
        POINT cursorPos{};
        if (GetCursorPos(&cursorPos) == FALSE) {
            return;
        }

        const int newX = static_cast<int>(dragStartWindowLeft + (cursorPos.x - dragStartCursorX));
        const int newY = static_cast<int>(dragStartWindowTop + (cursorPos.y - dragStartCursorY));
        hasCustomPosition = true;
        customPosX = newX;
        customPosY = newY;

        SetWindowPos(windowHandle, HWND_TOPMOST, newX, newY, 0, 0,
                     SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
        return;
    }

    if (!mouseTracking) {
        TRACKMOUSEEVENT trackEvent{};
        trackEvent.cbSize = sizeof(TRACKMOUSEEVENT);
        trackEvent.dwFlags = TME_LEAVE;
        trackEvent.hwndTrack = windowHandle;
        if (TrackMouseEvent(&trackEvent) != FALSE) {
            mouseTracking = true;
        }
    }

    const auto nextHovered = hitTestModeButton(x, y);
    if (nextHovered != hoveredMode) {
        hoveredMode = nextHovered;
        InvalidateRect(windowHandle, nullptr, FALSE);
    }
}

void WindowsMiniHud::handleMouseLeave() {
    mouseTracking = false;
    if (hoveredMode.has_value()) {
        hoveredMode.reset();
        if (windowHandle != nullptr) {
            InvalidateRect(windowHandle, nullptr, FALSE);
        }
    }
}

void WindowsMiniHud::handleLeftButtonUp(int x, int y) {
    if (dragging) {
        cancelDrag();
        return;
    }

    if (const auto clickedMode = hitTestModeButton(x, y); clickedMode.has_value()) {
        if (onSelectMode) {
            onSelectMode(*clickedMode);
        }
        return;
    }

    if (pointInHitRect(x, y, aboutButtonRect.left, aboutButtonRect.top, aboutButtonRect.right,
                       aboutButtonRect.bottom)) {
        if (onShowAbout) {
            onShowAbout();
        }
        return;
    }

    if (pointInHitRect(x, y, stopButtonRect.left, stopButtonRect.top, stopButtonRect.right,
                       stopButtonRect.bottom)) {
        if (onStop) {
            onStop();
        }
    }
}

void WindowsMiniHud::cancelDrag() {
    if (!dragging) {
        return;
    }
    dragging = false;
    if (GetCapture() == windowHandle) {
        ReleaseCapture();
    }
}

LRESULT CALLBACK WindowsMiniHud::windowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto* createStruct = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        auto* self = static_cast<WindowsMiniHud*>(createStruct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->windowHandle = hwnd;
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    auto* self = reinterpret_cast<WindowsMiniHud*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self == nullptr) {
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    switch (message) {
        case WM_MOUSEACTIVATE:
            // Never steal keyboard focus from the target application when clicked or dragged.
            return MA_NOACTIVATE;
        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                POINT cursorPos{};
                if (GetCursorPos(&cursorPos) != FALSE &&
                    ScreenToClient(hwnd, &cursorPos) != FALSE) {
                    const wchar_t* cursorId = self->isOverClickablePill(cursorPos.x, cursorPos.y)
                                                  ? IDC_HAND
                                                  : IDC_SIZEALL;
                    SetCursor(LoadCursorW(nullptr, cursorId));
                    return TRUE;
                }
            }
            return DefWindowProcW(hwnd, message, wParam, lParam);
        case WM_LBUTTONDOWN:
            self->handleLeftButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSEMOVE:
            self->handleMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_MOUSELEAVE:
            self->handleMouseLeave();
            return 0;
        case WM_LBUTTONUP:
            self->handleLeftButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;
        case WM_CAPTURECHANGED:
            self->dragging = false;
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            self->paint();
            return 0;
        case WM_DPICHANGED:
            self->positionOnForegroundMonitor();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        default:
            return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}

} // namespace mesharet::platform
