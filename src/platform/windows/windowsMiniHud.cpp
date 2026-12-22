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
#include <utility>

namespace mesharet::platform {

namespace {

constexpr wchar_t hudWindowClassName[] = L"KategoryMesharetMiniHud";

// Kategory CI color palette (AGENTS.md Section 5.2)
constexpr COLORREF colorDarkGray = RGB(87, 86, 86);        // #575656
constexpr COLORREF colorInactivePill = RGB(118, 117, 117); // subtle neutral pill
constexpr COLORREF colorHoverPill = RGB(140, 139, 139);    // hovered neutral pill
constexpr COLORREF colorGray80 = RGB(221, 221, 221);       // #DDDDDD
constexpr COLORREF colorGray60 = RGB(188, 187, 187);       // #BCBBBB
constexpr COLORREF colorGray40 = RGB(154, 153, 153);       // #9A9999
constexpr COLORREF colorRed = RGB(227, 6, 19);             // #E30613
constexpr COLORREF colorGreen = RGB(0, 234, 0);            // #00EA00
constexpr COLORREF colorOrange = RGB(255, 126, 0);         // #FF7E00
constexpr COLORREF colorOrangeMuted = RGB(186, 134, 72);   // dimmed attention pill
constexpr COLORREF colorOrangeMutedHover = RGB(206, 150, 82);
constexpr COLORREF colorDarkBlue = RGB(25, 118, 225);      // #1976E1
constexpr COLORREF colorDarkBlueHover = RGB(21, 101, 192); // #1565C0
constexpr COLORREF colorWhite = RGB(255, 255, 255);        // #FFFFFF
constexpr COLORREF colorBlack = RGB(0, 0, 0);              // #000000

constexpr int baseHudWidth = 590;
constexpr int baseHudHeight = 70;
constexpr int baseBottomMargin = 28;
constexpr UINT_PTR tooltipBaseId = 1;

struct PillColors {
    COLORREF background{colorInactivePill};
    COLORREF foreground{colorGray80};
};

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

[[nodiscard]] COLORREF resolveIndicatorColor(core::UiTone tone) noexcept {
    switch (tone) {
        case core::UiTone::positive:
            return colorGreen;
        case core::UiTone::urgent:
            return colorRed;
        case core::UiTone::attention:
            return colorOrange;
        case core::UiTone::attentionMuted:
            return colorOrangeMuted;
        case core::UiTone::processing:
        case core::UiTone::active:
            return colorDarkBlue;
        case core::UiTone::stop:
            return colorGray60;
        case core::UiTone::muted:
        case core::UiTone::neutral:
            return colorGray40;
    }
    return colorGray40;
}

[[nodiscard]] PillColors resolvePillColors(core::UiTone tone, bool hovered) noexcept {
    switch (tone) {
        case core::UiTone::active:
            return PillColors{
                .background = hovered ? colorDarkBlueHover : colorDarkBlue,
                .foreground = colorWhite,
            };
        case core::UiTone::processing:
            return PillColors{
                .background = colorDarkBlue,
                .foreground = colorWhite,
            };
        case core::UiTone::attention:
            return PillColors{
                .background = colorOrange,
                .foreground = colorBlack,
            };
        case core::UiTone::attentionMuted:
            return PillColors{
                .background = hovered ? colorOrangeMutedHover : colorOrangeMuted,
                .foreground = colorBlack,
            };
        case core::UiTone::urgent:
            return PillColors{
                .background = colorRed,
                .foreground = colorWhite,
            };
        case core::UiTone::positive:
            return PillColors{
                .background = colorGreen,
                .foreground = colorBlack,
            };
        case core::UiTone::stop:
            return PillColors{
                .background = hovered ? colorGray40 : colorGray60,
                .foreground = colorBlack,
            };
        case core::UiTone::muted:
            return PillColors{
                .background = hovered ? colorDarkBlue : colorGray40,
                .foreground = colorWhite,
            };
        case core::UiTone::neutral:
            return PillColors{
                .background = hovered ? colorHoverPill : colorInactivePill,
                .foreground = hovered ? colorWhite : colorGray80,
            };
    }
    return {};
}

[[nodiscard]] int resolvePillLogicalWidth(core::UiSizeHint sizeHint) noexcept {
    switch (sizeHint) {
        case core::UiSizeHint::compact:
            return 26;
        case core::UiSizeHint::standard:
            return 42;
        case core::UiSizeHint::wide:
            return 68;
    }
    return 42;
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
WindowsMiniHud::create(std::function<void(std::string)> onActionCallback) {
    onAction = std::move(onActionCallback);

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

    initializeTooltipWindow();
    return {};
}

void WindowsMiniHud::initializeTooltipWindow() {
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
}

void WindowsMiniHud::syncTooltips() {
    if (tooltipHandle == nullptr || windowHandle == nullptr) {
        return;
    }

    std::vector<std::pair<std::string, HitRect>> activeTooltips;
    activeTooltips.reserve(renderedPills.size());
    for (const auto& pill : renderedPills) {
        if (!pill.tooltip.empty()) {
            activeTooltips.emplace_back(pill.tooltip, pill.rect);
        }
    }

    bool textsChanged = (activeTooltips.size() != registeredTooltipTexts.size());
    if (!textsChanged) {
        for (std::size_t index = 0; index < activeTooltips.size(); ++index) {
            if (activeTooltips[index].first != registeredTooltipTexts[index]) {
                textsChanged = true;
                break;
            }
        }
    }

    if (textsChanged) {
        for (std::size_t index = 0; index < registeredTooltipTexts.size(); ++index) {
            TTTOOLINFOW delInfo{};
            delInfo.cbSize = sizeof(TTTOOLINFOW);
            delInfo.hwnd = windowHandle;
            delInfo.uId = tooltipBaseId + index;
            SendMessageW(tooltipHandle, TTM_DELTOOLW, 0, reinterpret_cast<LPARAM>(&delInfo));
        }

        registeredTooltipTexts.clear();
        registeredTooltipTexts.reserve(activeTooltips.size());
        for (std::size_t index = 0; index < activeTooltips.size(); ++index) {
            const auto& [textUtf8, hitRect] = activeTooltips[index];
            std::wstring wideText = utf8ToWide(textUtf8);
            TTTOOLINFOW toolInfo{};
            toolInfo.cbSize = sizeof(TTTOOLINFOW);
            toolInfo.uFlags = TTF_SUBCLASS;
            toolInfo.hwnd = windowHandle;
            toolInfo.uId = tooltipBaseId + index;
            toolInfo.lpszText = wideText.data();
            toolInfo.rect = RECT{hitRect.left, hitRect.top, hitRect.right, hitRect.bottom};
            SendMessageW(tooltipHandle, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&toolInfo));
            registeredTooltipTexts.push_back(textUtf8);
        }
        return;
    }

    for (std::size_t index = 0; index < activeTooltips.size(); ++index) {
        const HitRect& hitRect = activeTooltips[index].second;
        TTTOOLINFOW toolInfo{};
        toolInfo.cbSize = sizeof(TTTOOLINFOW);
        toolInfo.hwnd = windowHandle;
        toolInfo.uId = tooltipBaseId + index;
        toolInfo.rect = RECT{hitRect.left, hitRect.top, hitRect.right, hitRect.bottom};
        SendMessageW(tooltipHandle, TTM_NEWTOOLRECTW, 0, reinterpret_cast<LPARAM>(&toolInfo));
    }
}

void WindowsMiniHud::destroy() {
    cancelDrag();
    registeredTooltipTexts.clear();
    renderedPills.clear();
    if (tooltipHandle != nullptr) {
        DestroyWindow(tooltipHandle);
        tooltipHandle = nullptr;
    }
    if (windowHandle != nullptr) {
        DestroyWindow(windowHandle);
        windowHandle = nullptr;
    }
}

void WindowsMiniHud::show(core::HudSnapshot snapshot) {
    currentSnapshot = std::move(snapshot);
    if (windowHandle == nullptr) {
        return;
    }

    positionOnForegroundMonitor();
    InvalidateRect(windowHandle, nullptr, FALSE);
    UpdateWindow(windowHandle);
}

void WindowsMiniHud::update(core::HudSnapshot snapshot) {
    currentSnapshot = std::move(snapshot);
    if (windowHandle == nullptr) {
        return;
    }

    InvalidateRect(windowHandle, nullptr, FALSE);
}

void WindowsMiniHud::hide() {
    cancelDrag();
    hoveredPillId.reset();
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

    const COLORREF borderColor = resolveIndicatorColor(currentSnapshot.borderTone);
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

    const COLORREF dotColor = resolveIndicatorColor(currentSnapshot.dotTone);
    HBRUSH dotBrush = CreateSolidBrush(dotColor);
    HPEN dotPen = CreatePen(PS_SOLID, 1, dotColor);
    HGDIOBJ oldBrush = SelectObject(memDc, dotBrush);
    HGDIOBJ oldPen = SelectObject(memDc, dotPen);
    Ellipse(memDc, padX, dotY, padX + dotSize, dotY + dotSize);
    SelectObject(memDc, oldPen);
    SelectObject(memDc, oldBrush);
    DeleteObject(dotPen);
    DeleteObject(dotBrush);

    renderedPills.clear();
    renderedPills.reserve(currentSnapshot.pills.size());

    const int pillHeight = scaleDpi(22, dpi);
    const int pillTop = padY + ((topRowHeight - pillHeight) / 2);
    const int groupGap = scaleDpi(6, dpi);
    const int tightGap = scaleDpi(4, dpi);
    int rightEdge = width - padX;

    HGDIOBJ oldFont = SelectObject(memDc, badgeFont);

    // Lay out pills from right to left so their visual left-to-right order matches
    // currentSnapshot.pills regardless of how many pills core provides.
    for (std::size_t reverseIndex = currentSnapshot.pills.size(); reverseIndex > 0;
         --reverseIndex) {
        const std::size_t index = reverseIndex - 1U;
        const core::HudPillSpec& pill = currentSnapshot.pills[index];
        const int pillWidth = scaleDpi(resolvePillLogicalWidth(pill.sizeHint), dpi);
        RECT pillRect{rightEdge - pillWidth, pillTop, rightEdge, pillTop + pillHeight};

        const bool isHovered =
            pill.isClickable() && hoveredPillId.has_value() && (*hoveredPillId == pill.id);
        const PillColors colors = resolvePillColors(pill.tone, isHovered);

        drawRoundedPill(memDc, pillRect, pillRadius, colors.background);
        SetTextColor(memDc, colors.foreground);
        const std::wstring labelWide = utf8ToWide(pill.label);
        DrawTextW(memDc, labelWide.c_str(), -1, &pillRect,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        renderedPills.push_back(RenderedPill{
            .id = pill.id,
            .actionId = pill.actionId,
            .tooltip = pill.tooltip,
            .rect = {pillRect.left, pillRect.top, pillRect.right, pillRect.bottom},
            .clickable = pill.isClickable(),
        });

        const bool tightWithPrevious =
            (index > 0U) && currentSnapshot.pills[index - 1U].groupedWithNext;
        rightEdge = pillRect.left - (tightWithPrevious ? tightGap : groupGap);
    }

    syncTooltips();

    SelectObject(memDc, titleFont);
    SetTextColor(memDc, colorWhite);
    const std::wstring titleWide = utf8ToWide(currentSnapshot.title);
    RECT titleRect{padX + dotSize + scaleDpi(8, dpi), padY, rightEdge, padY + topRowHeight};
    DrawTextW(memDc, titleWide.c_str(), -1, &titleRect,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    SelectObject(memDc, statusFont);
    SetTextColor(memDc, colorGray80);
    const std::wstring statusWide = utf8ToWide(currentSnapshot.statusText);
    RECT statusRect{padX, padY + topRowHeight + scaleDpi(4, dpi), width - padX, height - padY};
    DrawTextW(memDc, statusWide.c_str(), -1, &statusRect,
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

const WindowsMiniHud::RenderedPill* WindowsMiniHud::hitTestClickablePill(int x,
                                                                         int y) const noexcept {
    for (const auto& pill : renderedPills) {
        if (pill.clickable && pointInHitRect(x, y, pill.rect.left, pill.rect.top, pill.rect.right,
                                             pill.rect.bottom)) {
            return &pill;
        }
    }
    return nullptr;
}

bool WindowsMiniHud::isOverClickablePill(int x, int y) const noexcept {
    return hitTestClickablePill(x, y) != nullptr;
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

    std::optional<std::string> nextHovered;
    if (const RenderedPill* pill = hitTestClickablePill(x, y); pill != nullptr) {
        nextHovered = pill->id;
    }
    if (nextHovered != hoveredPillId) {
        hoveredPillId = std::move(nextHovered);
        InvalidateRect(windowHandle, nullptr, FALSE);
    }
}

void WindowsMiniHud::handleMouseLeave() {
    mouseTracking = false;
    if (hoveredPillId.has_value()) {
        hoveredPillId.reset();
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

    if (const RenderedPill* clicked = hitTestClickablePill(x, y); clicked != nullptr) {
        if (onAction && !clicked->actionId.empty()) {
            onAction(clicked->actionId);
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
