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

#include "core/interactionModel.hpp"
#include "platform/desktopApp.hpp"
#include "platform/notifier.hpp"

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <print>

int main() {
    try {
        const auto app = mesharet::platform::createDesktopApp(mesharet::core::InteractionConfig{});
        const auto result = app->run();
        if (!result) {
            std::println(stderr, "Error: {}", result.error());
            const auto notifier = mesharet::platform::createGuiNotifier();
            if (const auto notifyResult = notifier->notify("mesharet - Error", result.error());
                !notifyResult) {
                std::println(stderr, "Notification error: {}", notifyResult.error());
            }
            return EXIT_FAILURE;
        }

        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        std::fputs("Fatal error: ", stderr);
        std::fputs(error.what(), stderr);
        std::fputc('\n', stderr);
        return EXIT_FAILURE;
    } catch (...) {
        std::fputs("Fatal unknown error.\n", stderr);
        return EXIT_FAILURE;
    }
}
