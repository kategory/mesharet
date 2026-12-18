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

#include <expected>
#include <string>

namespace mesharet::platform {

// Returns the effective OS autostart state for the current user.
// - Windows: checks HKCU\Software\Microsoft\Windows\CurrentVersion\Run\Mesharet.
// - Linux: evaluates XDG Autostart (~/.config/autostart/de.kategory.Mesharet.desktop and
//   /etc/xdg/autostart/de.kategory.Mesharet.desktop, respecting Hidden=true overrides).
[[nodiscard]] bool isAutostartEnabled();

// Enables or disables per-user OS autostart for the current Mesharet executable.
[[nodiscard]] std::expected<void, std::string> setAutostartEnabled(bool enabled);

} // namespace mesharet::platform
