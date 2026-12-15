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
#include <memory>
#include <string>
#include <string_view>

namespace mesharet::platform {

class INotifier {
public:
    virtual ~INotifier() = default;

    [[nodiscard]] virtual std::expected<void, std::string>
    notify(std::string_view title, std::string_view message) const = 0;
};

[[nodiscard]] std::unique_ptr<INotifier> createConsoleNotifier();
[[nodiscard]] std::unique_ptr<INotifier> createGuiNotifier();

} // namespace mesharet::platform
