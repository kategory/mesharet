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

#include "platform/autostart.hpp"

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

#include <format>
#include <string>
#include <vector>

namespace mesharet::platform {

namespace {

constexpr wchar_t runKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t runValueName[] = L"Mesharet";

[[nodiscard]] std::expected<std::wstring, std::string> currentExecutablePath() {
    std::vector<wchar_t> buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD length =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return std::unexpected(
                std::format("Failed to resolve current executable path (error {}).", GetLastError()));
        }
        if (length < buffer.size() - 1) {
            return std::wstring{buffer.data(), length};
        }
        buffer.resize(buffer.size() * 2U, L'\0');
    }
}

} // namespace

bool isAutostartEnabled() {
    HKEY runKey = nullptr;
    const LSTATUS openStatus =
        RegOpenKeyExW(HKEY_CURRENT_USER, runKeyPath, 0, KEY_QUERY_VALUE, &runKey);
    if (openStatus != ERROR_SUCCESS || runKey == nullptr) {
        return false;
    }

    DWORD valueType = 0;
    DWORD dataSize = 0;
    const LSTATUS queryStatus =
        RegQueryValueExW(runKey, runValueName, nullptr, &valueType, nullptr, &dataSize);
    RegCloseKey(runKey);

    return queryStatus == ERROR_SUCCESS && (valueType == REG_SZ || valueType == REG_EXPAND_SZ) &&
           dataSize > sizeof(wchar_t);
}

std::expected<void, std::string> setAutostartEnabled(bool enabled) {
    HKEY runKey = nullptr;
    const LSTATUS openStatus = RegCreateKeyExW(HKEY_CURRENT_USER, runKeyPath, 0, nullptr, 0,
                                               KEY_SET_VALUE, nullptr, &runKey, nullptr);
    if (openStatus != ERROR_SUCCESS || runKey == nullptr) {
        return std::unexpected(
            std::format("Failed to open Windows Run registry key (error {}).", openStatus));
    }

    if (!enabled) {
        const LSTATUS deleteStatus = RegDeleteValueW(runKey, runValueName);
        RegCloseKey(runKey);
        if (deleteStatus != ERROR_SUCCESS && deleteStatus != ERROR_FILE_NOT_FOUND) {
            return std::unexpected(
                std::format("Failed to remove Mesharet autostart entry (error {}).", deleteStatus));
        }
        return {};
    }

    const auto exePath = currentExecutablePath();
    if (!exePath) {
        RegCloseKey(runKey);
        return std::unexpected(exePath.error());
    }

    const std::wstring quotedCommand = L"\"" + *exePath + L"\"";
    const DWORD byteCount = static_cast<DWORD>((quotedCommand.size() + 1U) * sizeof(wchar_t));
    const LSTATUS setStatus =
        RegSetValueExW(runKey, runValueName, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(quotedCommand.c_str()), byteCount);
    RegCloseKey(runKey);

    if (setStatus != ERROR_SUCCESS) {
        return std::unexpected(
            std::format("Failed to write Mesharet autostart registry entry (error {}).", setStatus));
    }

    return {};
}

} // namespace mesharet::platform
