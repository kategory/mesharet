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

#include <string>
#include <string_view>

namespace mesharet::core {

namespace licenseInfo {

inline constexpr std::string_view applicationName = "Mesharet";
inline constexpr std::string_view applicationNameHebrew = "משרת";
inline constexpr std::string_view applicationDisplayName = "Mesharet (משרת)";
inline constexpr std::string_view vendorName = "Kategory";
inline constexpr std::string_view copyrightHolder = "Jörg Kunze";
inline constexpr std::string_view copyrightYears = "2026";
inline constexpr std::string_view copyrightLine = "Copyright (C) 2026 Jörg Kunze";
inline constexpr std::string_view spdxIdentifier = "GPL-3.0-or-later";
inline constexpr std::string_view licenseUrl = "https://www.gnu.org/licenses/";
inline constexpr std::string_view gplHtmlUrl = "https://gnu.org/licenses/gpl.html";
inline constexpr std::string_view thirdPartyLicensesFile = "THIRD_PARTY_LICENSES.md";

} // namespace licenseInfo

// Formats the classic GNU-style --version output for CLI entry points.
[[nodiscard]] std::string formatCliVersionNotice(std::string_view programName);

// Formats a concise plain-text About summary suitable for desktop dialogs and headless output.
[[nodiscard]] std::string formatAboutSummary();

} // namespace mesharet::core
