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

#include "platform/linux/linuxNotifier.hpp"

#include "platform/consoleNotifier.hpp"

#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdlib>
#include <string>
#include <vector>

namespace mesharet::platform {

namespace {

[[nodiscard]] bool hasGraphicalDisplay() {
    const char* display = std::getenv("DISPLAY");
    const char* waylandDisplay = std::getenv("WAYLAND_DISPLAY");
    return (display != nullptr && display[0] != '\0') ||
           (waylandDisplay != nullptr && waylandDisplay[0] != '\0');
}

[[nodiscard]] bool tryRunDialogCommand(std::vector<std::string> arguments) {
    if (arguments.empty()) {
        return false;
    }

    std::vector<char*> argv;
    argv.reserve(arguments.size() + 1);
    for (auto& arg : arguments) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);

    const pid_t pid = fork();
    if (pid < 0) {
        return false;
    }

    if (pid == 0) {
        execvp(argv[0], argv.data());
        _exit(127);
    }

    int status = 0;
    if (waitpid(pid, &status, 0) < 0) {
        return false;
    }

    if (WIFEXITED(status) && WEXITSTATUS(status) == 127) {
        return false;
    }

    return WIFEXITED(status);
}

} // namespace

std::expected<void, std::string> LinuxNotifier::notify(std::string_view title,
                                                       std::string_view message) const {
    if (hasGraphicalDisplay()) {
        const std::string titleStr{title};
        const std::string messageStr{message};

        if (tryRunDialogCommand(
                {"zenity", "--info", "--no-markup", "--title=" + titleStr,
                 "--text=" + messageStr})) {
            return {};
        }
        if (tryRunDialogCommand({"kdialog", "--title", titleStr, "--msgbox", messageStr})) {
            return {};
        }
        if (tryRunDialogCommand({"xmessage", "-center", messageStr})) {
            return {};
        }
    }

    // Automatic fallback to stdout on headless systems or when no dialog utility is installed.
    ConsoleNotifier fallbackNotifier;
    return fallbackNotifier.notify(title, message);
}

std::unique_ptr<INotifier> createGuiNotifier() {
    return std::make_unique<LinuxNotifier>();
}

} // namespace mesharet::platform
