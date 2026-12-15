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

#include "platform/windows/windowsTextInjector.hpp"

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

#include <cstring>
#include <string>
#include <vector>

namespace mesharet::platform {

namespace {

constexpr int clipboardOpenRetries = 8;
constexpr DWORD clipboardRetryDelayMs = 2;

[[nodiscard]] bool isKeyDown(int virtualKey) {
    return (GetAsyncKeyState(virtualKey) & 0x8000) != 0;
}

[[nodiscard]] std::expected<std::wstring, std::string> utf8ToWide(std::string_view input) {
    if (input.empty()) {
        return std::wstring{};
    }

    const int requiredSize =
        MultiByteToWideChar(CP_UTF8, 0, input.data(), static_cast<int>(input.size()), nullptr, 0);
    if (requiredSize <= 0) {
        return std::unexpected(std::string{"Failed to compute UTF-16 buffer size."});
    }

    std::wstring result(static_cast<std::size_t>(requiredSize), L'\0');
    const int written = MultiByteToWideChar(
        CP_UTF8, 0, input.data(), static_cast<int>(input.size()), result.data(), requiredSize);
    if (written <= 0) {
        return std::unexpected(std::string{"Failed to convert UTF-8 text to UTF-16."});
    }

    return result;
}

[[nodiscard]] std::size_t firstUtf8CodePointByteLength(std::string_view utf8Text) noexcept {
    if (utf8Text.empty()) {
        return 0;
    }

    const auto lead = static_cast<unsigned char>(utf8Text[0]);
    std::size_t length = 1;
    if ((lead & 0x80U) == 0U) {
        length = 1;
    } else if ((lead & 0xE0U) == 0xC0U) {
        length = 2;
    } else if ((lead & 0xF0U) == 0xE0U) {
        length = 3;
    } else if ((lead & 0xF8U) == 0xF0U) {
        length = 4;
    }

    return (length <= utf8Text.size()) ? length : utf8Text.size();
}

[[nodiscard]] bool openClipboardWithRetry(HWND owner) {
    for (int attempt = 0; attempt < clipboardOpenRetries; ++attempt) {
        if (OpenClipboard(owner) != FALSE) {
            return true;
        }
        Sleep(clipboardRetryDelayMs);
    }
    return false;
}

[[nodiscard]] bool setClipboardDwordFormat(const wchar_t* formatName, DWORD value) {
    const UINT formatId = RegisterClipboardFormatW(formatName);
    if (formatId == 0) {
        return false;
    }

    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, sizeof(DWORD));
    if (memory == nullptr) {
        return false;
    }

    void* locked = GlobalLock(memory);
    if (locked == nullptr) {
        GlobalFree(memory);
        return false;
    }
    std::memcpy(locked, &value, sizeof(DWORD));
    GlobalUnlock(memory);

    if (SetClipboardData(formatId, memory) == nullptr) {
        GlobalFree(memory);
        return false;
    }
    return true;
}

[[nodiscard]] bool setClipboardUnicodeText(const wchar_t* text, std::size_t charCountWithNull) {
    const std::size_t byteCount = charCountWithNull * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, byteCount);
    if (memory == nullptr) {
        return false;
    }

    void* locked = GlobalLock(memory);
    if (locked == nullptr) {
        GlobalFree(memory);
        return false;
    }

    std::memcpy(locked, text, byteCount);
    GlobalUnlock(memory);

    if (SetClipboardData(CF_UNICODETEXT, memory) == nullptr) {
        GlobalFree(memory);
        return false;
    }
    return true;
}

void markClipboardPrivateToApp() {
    // Standard Windows 10/11 formats that prevent temporary clipboard writes from appearing in
    // Clipboard History (Win+V) or syncing to Cloud Clipboard.
    (void)setClipboardDwordFormat(L"ExcludeClipboardContentFromMonitorProcessing", 1);
    (void)setClipboardDwordFormat(L"CanIncludeInClipboardHistory", 0);
    (void)setClipboardDwordFormat(L"CanUploadToCloudClipboard", 0);
}

void appendVirtualKeyEvent(std::vector<INPUT>& inputs, WORD virtualKey, bool keyUp,
                           bool extended = false) {
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = virtualKey;
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(virtualKey, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = (keyUp ? KEYEVENTF_KEYUP : 0U) | (extended ? KEYEVENTF_EXTENDEDKEY : 0U);
    input.ki.dwExtraInfo = static_cast<ULONG_PTR>(mesharetInjectedExtraInfo);
    inputs.push_back(input);
}

void appendUnicodeCodeUnit(std::vector<INPUT>& inputs, wchar_t codeUnit) {
    INPUT keyDown{};
    keyDown.type = INPUT_KEYBOARD;
    keyDown.ki.wVk = 0;
    keyDown.ki.wScan = static_cast<WORD>(codeUnit);
    keyDown.ki.dwFlags = KEYEVENTF_UNICODE;
    keyDown.ki.dwExtraInfo = static_cast<ULONG_PTR>(mesharetInjectedExtraInfo);
    inputs.push_back(keyDown);

    INPUT keyUp = keyDown;
    keyUp.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
    inputs.push_back(keyUp);
}

void appendReleaseHeldShiftAlt(std::vector<INPUT>& inputs) {
    if (isKeyDown(VK_LSHIFT)) {
        appendVirtualKeyEvent(inputs, VK_LSHIFT, true);
    }
    if (isKeyDown(VK_RSHIFT)) {
        appendVirtualKeyEvent(inputs, VK_RSHIFT, true);
    }
    if (isKeyDown(VK_LMENU)) {
        appendVirtualKeyEvent(inputs, VK_LMENU, true);
    }
    if (isKeyDown(VK_RMENU)) {
        appendVirtualKeyEvent(inputs, VK_RMENU, true);
    }
}

[[nodiscard]] std::expected<void, std::string> sendInputs(std::vector<INPUT>& inputs) {
    if (inputs.empty()) {
        return {};
    }

    const UINT sent =
        SendInput(static_cast<UINT>(inputs.size()), inputs.data(), static_cast<int>(sizeof(INPUT)));
    if (sent != static_cast<UINT>(inputs.size())) {
        return std::unexpected(
            std::string{"SendInput delivered fewer keyboard events than requested."});
    }
    return {};
}

} // namespace

std::expected<std::string, std::string>
WindowsTextInjector::sendFirstCharacter(std::string_view utf8Text) const {
    if (utf8Text.empty()) {
        return std::string{};
    }

    // Do not send control/newline characters as the cell-opening prefix; let Ctrl+V paste all.
    const char firstByte = utf8Text.front();
    if (firstByte == '\r' || firstByte == '\n' || firstByte == '\t') {
        return std::string{utf8Text};
    }

    const std::size_t firstCharBytes = firstUtf8CodePointByteLength(utf8Text);
    const std::string_view firstCharUtf8 = utf8Text.substr(0, firstCharBytes);
    const std::string remainder{utf8Text.substr(firstCharBytes)};

    const auto wideFirst = utf8ToWide(firstCharUtf8);
    if (!wideFirst) {
        return std::unexpected(wideFirst.error());
    }

    std::vector<INPUT> inputs;
    inputs.reserve(8);
    appendReleaseHeldShiftAlt(inputs);
    for (const wchar_t codeUnit : *wideFirst) {
        appendUnicodeCodeUnit(inputs, codeUnit);
    }

    if (const auto result = sendInputs(inputs); !result) {
        return std::unexpected(result.error());
    }

    return remainder;
}

std::expected<void, std::string> WindowsTextInjector::beginPasteText(HWND__* clipboardOwner,
                                                                     std::string_view utf8Text) {
    if (utf8Text.empty()) {
        return {};
    }

    const auto wideText = utf8ToWide(utf8Text);
    if (!wideText) {
        return std::unexpected(wideText.error());
    }

    if (!openClipboardWithRetry(clipboardOwner)) {
        return std::unexpected(std::string{"Clipboard is busy; could not paste text."});
    }

    // Preserve the user's previous plain-text clipboard once per burst so rapid consecutive
    // control-key presses don't overwrite the original snapshot.
    if (!savedClipboard.has_value()) {
        ClipboardSnapshot snapshot{};
        if (IsClipboardFormatAvailable(CF_UNICODETEXT) != FALSE) {
            HANDLE existingHandle = GetClipboardData(CF_UNICODETEXT);
            if (existingHandle != nullptr) {
                const auto* existingText = static_cast<const wchar_t*>(GlobalLock(existingHandle));
                if (existingText != nullptr) {
                    const std::size_t maxChars = GlobalSize(existingHandle) / sizeof(wchar_t);
                    std::size_t length = 0;
                    while (length < maxChars && existingText[length] != L'\0') {
                        ++length;
                    }
                    snapshot.hadUnicodeText = true;
                    snapshot.unicodeTextData.assign(existingText, existingText + length);
                    snapshot.unicodeTextData.push_back(L'\0');
                    GlobalUnlock(existingHandle);
                }
            }
        }
        savedClipboard = std::move(snapshot);
    }

    if (EmptyClipboard() == FALSE) {
        CloseClipboard();
        return std::unexpected(std::string{"Failed to clear Windows clipboard."});
    }

    const bool writeOk = setClipboardUnicodeText(wideText->c_str(), wideText->size() + 1);
    if (writeOk) {
        markClipboardPrivateToApp();
    }
    CloseClipboard();

    if (!writeOk) {
        return std::unexpected(std::string{"Failed to write text to Windows clipboard."});
    }

    lastInjectedSequenceNumber = GetClipboardSequenceNumber();

    std::vector<INPUT> inputs;
    inputs.reserve(8);
    appendReleaseHeldShiftAlt(inputs);
    appendVirtualKeyEvent(inputs, VK_LCONTROL, false);
    appendVirtualKeyEvent(inputs, 'V', false);
    appendVirtualKeyEvent(inputs, 'V', true);
    appendVirtualKeyEvent(inputs, VK_LCONTROL, true);

    return sendInputs(inputs);
}

std::expected<void, std::string>
WindowsTextInjector::sendFollowUpKey(core::FollowUpKey followUpKey) const {
    std::vector<INPUT> inputs;
    inputs.reserve(4);

    switch (followUpKey) {
        case core::FollowUpKey::none:
            return {};
        case core::FollowUpKey::enter:
            appendVirtualKeyEvent(inputs, VK_RETURN, false);
            appendVirtualKeyEvent(inputs, VK_RETURN, true);
            break;
        case core::FollowUpKey::tab:
            appendVirtualKeyEvent(inputs, VK_TAB, false);
            appendVirtualKeyEvent(inputs, VK_TAB, true);
            break;
        case core::FollowUpKey::shiftEnter: {
            const bool shiftAlreadyDown = isKeyDown(VK_SHIFT);
            if (!shiftAlreadyDown) {
                appendVirtualKeyEvent(inputs, VK_LSHIFT, false);
            }
            appendVirtualKeyEvent(inputs, VK_RETURN, false);
            appendVirtualKeyEvent(inputs, VK_RETURN, true);
            if (!shiftAlreadyDown) {
                appendVirtualKeyEvent(inputs, VK_LSHIFT, true);
            }
            break;
        }
        case core::FollowUpKey::arrowUp:
            appendVirtualKeyEvent(inputs, VK_UP, false, true);
            appendVirtualKeyEvent(inputs, VK_UP, true, true);
            break;
        case core::FollowUpKey::arrowDown:
            appendVirtualKeyEvent(inputs, VK_DOWN, false, true);
            appendVirtualKeyEvent(inputs, VK_DOWN, true, true);
            break;
        case core::FollowUpKey::arrowLeft:
            appendVirtualKeyEvent(inputs, VK_LEFT, false, true);
            appendVirtualKeyEvent(inputs, VK_LEFT, true, true);
            break;
        case core::FollowUpKey::arrowRight:
            appendVirtualKeyEvent(inputs, VK_RIGHT, false, true);
            appendVirtualKeyEvent(inputs, VK_RIGHT, true, true);
            break;
    }

    return sendInputs(inputs);
}

std::expected<void, std::string>
WindowsTextInjector::copyTextToClipboardPermanently(HWND__* clipboardOwner,
                                                    std::string_view utf8Text) {
    savedClipboard.reset();

    if (utf8Text.empty()) {
        return {};
    }

    const auto wideText = utf8ToWide(utf8Text);
    if (!wideText) {
        return std::unexpected(wideText.error());
    }

    if (!openClipboardWithRetry(clipboardOwner)) {
        return std::unexpected(
            std::string{"Clipboard is busy; could not rescue text to clipboard."});
    }

    if (EmptyClipboard() == FALSE) {
        CloseClipboard();
        return std::unexpected(std::string{"Failed to clear Windows clipboard."});
    }

    const bool writeOk = setClipboardUnicodeText(wideText->c_str(), wideText->size() + 1);
    CloseClipboard();

    if (!writeOk) {
        return std::unexpected(std::string{"Failed to copy text to Windows clipboard."});
    }

    return {};
}

void WindowsTextInjector::restoreClipboardIfUnchanged(HWND__* clipboardOwner) {
    if (!savedClipboard.has_value()) {
        return;
    }

    const ClipboardSnapshot snapshot = std::move(*savedClipboard);
    savedClipboard.reset();

    // If the user copied something else in the meantime, do not clobber their new clipboard.
    if (GetClipboardSequenceNumber() != lastInjectedSequenceNumber) {
        return;
    }

    if (!openClipboardWithRetry(clipboardOwner)) {
        return;
    }

    if (EmptyClipboard() != FALSE && snapshot.hadUnicodeText && !snapshot.unicodeTextData.empty()) {
        (void)setClipboardUnicodeText(snapshot.unicodeTextData.data(),
                                      snapshot.unicodeTextData.size());
        markClipboardPrivateToApp();
    }

    CloseClipboard();
}

bool WindowsTextInjector::hasPendingClipboardRestore() const noexcept {
    return savedClipboard.has_value();
}

} // namespace mesharet::platform
