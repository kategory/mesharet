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

#include "core/interactionModel.hpp"

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct HWND__;

namespace mesharet::platform {

// Tag attached to SendInput events so our low-level keyboard hook never re-intercepts them.
inline constexpr std::uintptr_t mesharetInjectedExtraInfo = 0x4D534852ULL;

class WindowsTextInjector {
public:
    // Sends only the first Unicode code point via SendInput(KEYEVENTF_UNICODE) so spreadsheet cells
    // (Excel, LibreOffice Calc, Google Sheets) enter active cell-edit mode without triggering
    // Windows 11's multi-character VK_PACKET coalescing bug. Returns the remaining UTF-8 text.
    [[nodiscard]] std::expected<std::string, std::string>
    sendFirstCharacter(std::string_view utf8Text) const;

    // Places utf8Text on the Windows clipboard (excluding it from Win11 Clipboard History),
    // snapshots the user's previous plain-text clipboard once per burst, and sends Ctrl+V.
    [[nodiscard]] std::expected<void, std::string> beginPasteText(HWND__* clipboardOwner,
                                                                  std::string_view utf8Text);

    // Sends the optional follow-up control key (Enter, Shift+Enter, Tab, or Arrow keys).
    [[nodiscard]] std::expected<void, std::string>
    sendFollowUpKey(core::FollowUpKey followUpKey) const;

    // Copies rescued text to the user's clipboard permanently (safety net on focus/click change)
    // and cancels any pending clipboard restoration.
    [[nodiscard]] std::expected<void, std::string>
    copyTextToClipboardPermanently(HWND__* clipboardOwner, std::string_view utf8Text);

    // Restores the snapshotted user clipboard if no other application modified the clipboard since
    // our last temporary paste.
    void restoreClipboardIfUnchanged(HWND__* clipboardOwner);

    [[nodiscard]] bool hasPendingClipboardRestore() const noexcept;

private:
    struct ClipboardSnapshot {
        bool hadUnicodeText{false};
        std::vector<wchar_t> unicodeTextData;
    };

    std::optional<ClipboardSnapshot> savedClipboard;
    unsigned long lastInjectedSequenceNumber{0};
};

} // namespace mesharet::platform
